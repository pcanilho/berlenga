/**************************************************************************/
/*  physx_water_surface_3d.cpp                                            */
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

#include "physx_water_surface_3d.h"

#include "flow_poisson.h"
#include "physx_water_wake_3d.h"
#include "water_foam_shared.h"
#include "water_raster_reflections.h"
#include "water_sediment.h"
#include "water_types.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/face3.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"

#include "modules/modules_enabled.gen.h" // MODULE_TERRAIN_DEFORM_ENABLED
#ifdef MODULE_TERRAIN_DEFORM_ENABLED
#include "modules/terrain_deform/world_cache.h"
#endif
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/gpu_particles_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/curve_texture.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/sky.h"

#include "modules/modules_enabled.gen.h" // For weather.
#ifdef MODULE_WEATHER_ENABLED
#include "modules/weather/weather_map_3d.h"
#include "modules/weather/weather_runoff_3d.h"
#endif
#include "scene/resources/environment.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/particle_process_material.h"
#include "scene/resources/shader.h"
#include "scene/resources/shader_replacement.h"
#include "scene/resources/texture_rd.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"

namespace {
// A plain spatial Shader (Godot's own shading language, NOT the RD compute
// shaders the rest of this module uses). Displaces the mesh's own VERTEX.y
// by two independently-sampled height fields (ripple + FFT ocean, summed)
// sampled directly from the solver's shared-RenderingDevice textures via
// Texture2DRD; the separate CPU readback cache is only for sample_height().
//
// Real transparency via Godot's own GPU alpha blending (ALPHA, blend_mix),
// not manual screen-space refraction. An earlier version manually sampled
// hint_screen_texture and composited by hand -- confirmed via direct testing
// that this custom engine build's screen-texture capture reads severely
// overbright (even attenuated to 15% strength it still blew the surface to
// solid white; the engine has no REFRACTION built-in either, confirmed
// directly against servers/rendering/shader_types.cpp, so that wasn't an
// option). Real GPU alpha blending sidesteps the broken capture path
// entirely -- the renderer composites against whatever's already correctly
// drawn underneath, no re-sampling needed. Loses the distortion detail a
// real refraction offset would add; not worth it while the capture itself
// is broken.
//
// Real per-vertex normals from a central-difference of the SAME combined
// height field the vertex is displaced by -- the surface used to move but
// never actually shade like it moved, which was a real, separate
// contributor to an earlier "looks flat" complaint. Feeds a small, bounded,
// self-contained shading term in fragment() (emission, not Godot's real
// PBR NORMAL) -- see fragment()'s own comment for why real PBR lighting on
// this material caused a genuine overexposure bug.
const char *WATER_SHADER_SRC_HEAD = R"(
shader_type spatial;
// The same source builds four materials. Plain: the surface. BREAKER_LIP: the plunging lips' sheet, whose
// vertices are already in place (so the path tracer reads its mesh as it is). UNDERWATER_SURFACE: its next pass while
// the camera is under water, the surface seen from below. UNDERWATER_FOG: a full screen pass that fogs
// what lies under the water and splits the image at the water line (see "The camera under water").
#if defined(UNDERWATER_FOG)
render_mode blend_mix, cull_disabled, unshaded, fog_disabled, depth_test_disabled, depth_draw_never, shadows_disabled, rt_vertex_static;
#elif defined(UNDERWATER_SURFACE)
render_mode blend_mix, cull_disabled, unshaded, fog_disabled, depth_draw_never, shadows_disabled;
#elif defined(BREAKER_LIP) && defined(RT) && defined(BREAKER_LIP_GPU)
// The rings are shaped in vertex() from a texture rewritten every tick: captured every frame.
render_mode cull_disabled, rt_blas_rebuild, rt_vertex_dynamic;
#elif defined(BREAKER_LIP) && defined(RT)
render_mode cull_disabled, rt_blas_rebuild;
#elif defined(RT)
// The path tracer's copy (the shader is compiled again with RT defined) is a
// real water surface instead: a medium boundary with IOR and absorption, so it
// bends light, tints with depth and casts caustics, lit by the scene's own
// lights. The raster look below stays as it is.
render_mode cull_disabled;
#else
// Lit, but open water writes only EMISSION (see the end of fragment()), so only foam and wet sand take the
// scene's light.
render_mode blend_mix, cull_disabled;
#endif

// The Compatibility renderer has no compute shaders, so the solver never runs there and none of its textures exist: the
// surface draws what the CPU makes (shore waves, contact foam, the still depth). OpenGL ES 3 promises 16 textures a stage,
// so the solver's aren't declared at all; their reads give what the empty ones held.
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY && !defined(RT)
#define WATER_NO_SOLVER
#define ocean_tex(m_tex, m_xz) vec4(0.0)
#define cascade_tex(m_tex, m_domain, m_xz) vec4(0.0)
#define wave_tex(m_tex, m_domain, m_xz, m_tb, m_o, m_w) vec4(0.0)
#define solver_tex(m_tex, m_uv) vec4(0.0)
#define solver_grid(m_tex, m_uv) vec4(0.0)
#define ripple_height_at(m_uv) water_level
#else
#define solver_tex(m_tex, m_uv) texture(m_tex, m_uv)
#define solver_grid(m_tex, m_uv) grid_bspline(m_tex, m_uv)
#define ripple_height_at(m_uv) texture(ripple_height_tex, m_uv).r
#endif

// Feature variants (PhysXWaterSurface3D::_shader_variant()): the node compiles in only the features it has on, so a
// feature it leaves off costs no compile time (the driver drops the code behind a constant false, as with Unity's
// shader_feature keywords or Unreal's static switches). Each WF_ name is its uniform where the feature is compiled in
// (WATER_ALL_FEATURES: physics/physx/water/shader_feature_variants off) and false where it isn't; the node only
// sets the uniform true in a variant that has it, so the picture is the same.
#if defined(WATER_ALL_FEATURES) || defined(WATER_SHORE_WAVES)
#define WATER_HAS_SHORE_WAVES
#define WF_SHORE_WAVES_ENABLED shore_waves_enabled
#else
#define WF_SHORE_WAVES_ENABLED false
#endif
#if (defined(WATER_ALL_FEATURES) || defined(WATER_DETAIL)) && !defined(WATER_NO_SOLVER)
#define WATER_HAS_DETAIL
#define WF_DETAIL_ENABLED detail_enabled
#define WF_DETAIL_GEOMETRY detail_geometry
#else
#define WF_DETAIL_ENABLED false
#define WF_DETAIL_GEOMETRY false
#endif
#if defined(WATER_ALL_FEATURES) || defined(WATER_CONTACT_FOAM)
#define WATER_HAS_CONTACT_FOAM
#define WF_CONTACT_FOAM_ON contact_foam_on
#else
#define WF_CONTACT_FOAM_ON false
#endif
#if defined(WATER_ALL_FEATURES) || defined(WATER_FLOW)
#define WATER_HAS_FLOW
#define WF_FLOW_BAKED flow_baked
#ifdef WATER_NO_SOLVER
#define WF_FLOW_FOAM_LIVE false
#define WF_FLOW_ADVECTED false
#else
#define WF_FLOW_FOAM_LIVE flow_foam_live
#define WF_FLOW_ADVECTED flow_advected
#endif
#define WF_PLUME_ENABLED plume_enabled
#else
#define WF_FLOW_BAKED false
#define WF_FLOW_FOAM_LIVE false
#define WF_FLOW_ADVECTED false
#define WF_PLUME_ENABLED false
#endif
#if defined(WATER_ALL_FEATURES) || defined(WATER_SHORE_GROUND)
#define WATER_HAS_SHORE_GROUND
#define WF_SHORE_GROUND_ON shore_ground_on
#else
#define WF_SHORE_GROUND_ON false
#endif
// NORMAL_MODE_PER_VERTEX (and the editor's still sheet): vertex()'s own normal and foam. Left out where the pixel makes
// them (the default): the path tracer runs vertex() in its hit shaders, the any-hit included, and compiled it there.
#if defined(WATER_ALL_FEATURES) || defined(WATER_VERTEX_NORMALS)
#define WATER_HAS_VERTEX_NORMALS
#define WF_PER_PIXEL_NORMALS per_pixel_normals
#else
#define WF_PER_PIXEL_NORMALS true
#endif

#ifndef WATER_NO_SOLVER
uniform sampler2D ripple_height_tex : hint_default_black, filter_linear, repeat_disable;
uniform sampler2D ocean_height_tex : hint_default_black, filter_linear, repeat_enable;
#endif
// Ocean chop multiplier over the ripple domain: 1 in deep water, fading to 0
// at the waterline (set by PhysXWaterSurface3D when it has a seabed).
#ifndef WATER_NO_SOLVER
uniform sampler2D ocean_fade_tex : hint_default_white, filter_linear, repeat_disable;
#endif
// Choppy horizontal displacement (x, z) of the ocean layer; scaled by
// choppiness (both set by PhysXWaterSurface3D).
#ifndef WATER_NO_SOLVER
uniform sampler2D ocean_disp_tex : hint_default_black, filter_linear, repeat_enable;
#endif
uniform float choppiness = 1.0;
// The foam pass's Jacobian threshold (PhysXWaterSurface3D::foam_threshold),
// for whitecaps where the cascades together fold the surface (very low: off).
uniform float foam_crest_threshold = -100.0;
// Spilling rollers (docs/ideas/water.md "Sharper crests and breaking lips"): the turbulent white water riding
// a breaking crest, raised as geometry, as a share of the crest's height.
uniform float roller_strength : hint_range(0.0, 2.0, 0.01) = 1.0;
uniform vec2 roller_dir = vec2(0.0, 1.0); // the waves' (the wind's) direction
// Ocean slopes and displacement derivatives (dh/dx, dh/dz, dDx/dx, dDz/dz),
// straight from the FFT, for exact per-pixel normals and foam.
#ifndef WATER_NO_SOLVER
uniform sampler2D ocean_deriv_tex : hint_default_black, filter_linear, repeat_enable;
#endif
// true: normals and foam per pixel from ocean_deriv_tex (smooth crests at any
// mesh density). false: per vertex, from finite differences of the displaced
// mesh (set by PhysXWaterSurface3D::normal_mode).
uniform bool per_pixel_normals = true;
uniform vec2 ripple_domain_size = vec2(20.0, 20.0);
uniform vec2 ocean_domain_size = vec2(40.0, 40.0);
// Wave cascades past the first (PhysXWaterSurface3D::wave_cascades): larger
// tiles carrying the longer waves, summed with ocean_*_tex.
uniform int wave_cascade_count = 1;
uniform vec2 cascade_domain_1 = vec2(240.0);
uniform vec2 cascade_domain_2 = vec2(1440.0);
uniform vec2 cascade_domain_3 = vec2(8640.0);
#ifndef WATER_NO_SOLVER
uniform sampler2D cascade_height_1 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_height_2 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_height_3 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_disp_1 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_disp_2 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_disp_3 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_deriv_1 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_deriv_2 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_deriv_3 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_foam_1 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_foam_2 : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D cascade_foam_3 : hint_default_black, filter_linear, repeat_enable;
#endif
// Detail waves (docs/ideas/water.md "Ocean detail"): a small tile of the short waves, for the per-pixel normal only.
uniform bool detail_enabled = false;
#ifndef WATER_NO_SOLVER
uniform sampler2D detail_deriv_tex : hint_default_black, filter_linear, repeat_enable;
#endif
// Its height and sideways displacement, added to the geometry where the open sea mesh's step can carry them.
#ifndef WATER_NO_SOLVER
uniform sampler2D detail_height_tex : hint_default_black, filter_linear, repeat_enable;
uniform sampler2D detail_disp_tex : hint_default_black, filter_linear, repeat_enable;
#endif
uniform bool detail_geometry = false;
// The open sea mesh's vertex step at the camera (m) and its growth per ring (0: not that mesh).
uniform float mesh_near_step = 0.0;
uniform float mesh_growth = 0.08;
uniform float mesh_core_step = 0.6; // the even core's spacing (m), kept out to its half-size
uniform bool mesh_open = false; // the camera-centred open sea mesh (its step grows with distance)
uniform float mesh_core_half = 20.0;
uniform vec2 detail_domain = vec2(5.0);
uniform float detail_texel = 0.04;
uniform float detail_k_min = 5.0; // rad/m, where the band starts
// Its mean square slope, handed to the roughness where a pixel is too large to show it (Bruneton et al. 2010).
uniform float detail_variance = 0.0;
// Far-sea filtering (Bruneton, Neyret and Holzschuch 2010) for every cascade: per cascade (0..3) the band of
// wavenumbers it carries (rad/m) and that band's mean square slope. Where a pixel is too large to show a band's
// waves, they leave the normal and their slope variance goes to the roughness: the far sea keeps its sheen and
// glitter instead of shimmering into speckles and brushed streaks. far_filter 0 turns it off (for comparison).
uniform float far_filter : hint_range(0.0, 1.0) = 1.0;
uniform vec4 cascade_k_lo = vec4(1.0);
uniform vec4 cascade_k_hi = vec4(2.0);
uniform vec4 cascade_variance = vec4(0.0);
// Bubbles under foam (docs/ideas/water.md "Ocean detail"): the plume a breaking crest drives down scatters light
// back up through the water above it (Crest's "foam bubbles"; War Thunder's "milkiness").
uniform vec3 bubble_color : source_color = vec3(0.42, 0.88, 0.80);
uniform float bubble_strength : hint_range(0.0, 2.0, 0.01) = 1.2;
uniform float bubble_depth : hint_range(0.0, 3.0, 0.01) = 0.6; // m, the plume's mean depth (parallax)
uniform float bubble_scattering : hint_range(0.0, 20.0, 0.1) = 4.0; // 1/m added to the path tracer's water
// Shore waves (PhysXWaterSurface3D::shore_waves), on the ripple grid: a = (phase,
// height) of trains 1 and 2, b = their phase gradients (k times the direction of
// travel, world xz); omega = each train's angular frequency.
uniform bool shore_waves_enabled = false;
#if defined(WATER_HAS_SHORE_WAVES) || !defined(WATER_NO_SOLVER)
uniform sampler2D shore_wave_tex_a : hint_default_black, filter_linear, repeat_disable;
uniform sampler2D shore_wave_tex_b : hint_default_black, filter_linear, repeat_disable;
uniform sampler2D shore_wave_tex_c : hint_default_black, filter_linear, repeat_disable;
#endif
uniform vec2 shore_wave_omega = vec2(0.785, 0.695);
uniform float shore_curl = 1.0;
#if defined(BREAKER_LIP_GPU)
// The plunging lips shaped here (physics/physx_3d/water/breakers_gpu): one record of four texels per ring of the
// lip (PhysXWaterSurface3D::_breakers_compute()), 256 records a row; the mesh is ring slots whose UV2 is (slot,
// vertex in the ring), lip_samples + 1 vertices along the top and as many back underneath.
uniform sampler2D lip_rings_tex : filter_nearest, repeat_disable;
uniform int lip_samples = 8;
// physics/physx_3d/water/breakers_gpu_root: each ring moved so its root sits on the surface this frame draws (the
// crest heights come from the CPU readbacks, a frame or more behind the GPU's).
uniform bool lip_root_on_surface = false;
// physics/physx_3d/water/breakers_gpu_splash: each slot carries a second tube, the splash-up the landed jet throws.
uniform bool lip_splash = false;
#endif
uniform float shore_groups = 1.0;
const float BREAKER = 0.78;
// World XZ both height fields are centered on (set by PhysXWaterSurface3D).
uniform vec2 grid_center = vec2(0.0);
// Open, deep sea past the simulated square (PhysXWaterSurface3D::open_sea_beyond) instead of the edge's seabed.
uniform bool open_sea_beyond = false;
// World xz the whole open-water mesh is moved by, so its dense core stays
// under the camera; set by the node every frame.
uniform vec2 mesh_offset = vec2(0.0);
// Moving wake grids (PhysXWaterWake3D), up to four: height textures and
// their rects (xy world xz of the corner, z side length -- 0 = unused, w how
// much the wake fades out over the shore ripple grid, 0..1).
#ifndef WATER_NO_SOLVER
uniform sampler2D wake_height_0 : hint_default_black, filter_linear, repeat_disable;
uniform sampler2D wake_height_1 : hint_default_black, filter_linear, repeat_disable;
uniform sampler2D wake_height_2 : hint_default_black, filter_linear, repeat_disable;
uniform sampler2D wake_height_3 : hint_default_black, filter_linear, repeat_disable;
#endif
uniform vec4 wake_rect_0 = vec4(0.0);
uniform vec4 wake_rect_1 = vec4(0.0);
uniform vec4 wake_rect_2 = vec4(0.0);
uniform vec4 wake_rect_3 = vec4(0.0);
// White water round bodies breaking the surface (docs/ideas/water.md "White water round bodies in the water"): the
// node's foam grid round the camera (b: foam 0..1, world-fixed) and its rect (xy corner, z side; 0 = none).
#ifndef WATER_NO_SOLVER
uniform sampler2D body_foam_tex : hint_default_black, filter_linear, repeat_disable;
#endif
uniform vec4 body_foam_rect = vec4(0.0);
// Mean surface height (node-relative), what the ripple layer settles back to
// past the edge of its domain when the surface is rendered further out.
uniform float water_level = 0.0;
// Animation clock for the shore noise, set by PhysXWaterSurface3D while the
// game runs -- not the shader's built-in clock: a material that reads it makes
// the editor redraw its 3D view every frame, and with a big scene open that
// ate half of Play Scene's frame rate. In the editor this stays 0 (the water
// is a static preview there anyway).
uniform float water_time = 0.0;
uniform vec4 water_color : source_color = vec4(0.09, 0.32, 0.42, 0.65);
// Light absorbed per metre of water, red, green and blue (the path tracer's medium; raster's clear water uses it
// too): open sea of chlorophyll 0.16 mg/m3 (Babin et al. 2003's Atlantic mean), from pure water (Pope and Fry
// 1997), its particles (Bricaud et al. 1998) and CDOM at 0.2 of their absorption at 440 nm, slope 0.014 (the
// Case 1 model, Mobley's Ocean Optics Web Book), each spectrum taken over the sRGB channels under sunlight
// along a 2 m path (docs/ideas/water-parameters.md).
uniform vec3 pathtraced_absorption = vec3(0.202, 0.058, 0.026);
// The body's suspended load (WorldWater sediment) in the medium, added to the water's own (water_sediment.h).
uniform vec3 sediment_absorption = vec3(0.0);
// Light scattered per metre -- what gives deep water its blue body colour instead of black: pure sea water's
// (Morel 1974) and the same sea's particles, 0.30 Chl^0.62 (550 / lambda) (Gordon and Morel 1983), over the
// sRGB channels as the absorption above -- and how much it keeps going
// forward: Petzold's average-particle phase function has mean cosine 0.924 (Mobley, Ocean Optics Web Book,
// "The Henyey-Greenstein phase function"); with pure water's own (symmetric) share of the scattering above, the
// mix's is 0.90. Higher = milkier. Measured values: docs/ideas/water-parameters.md.
uniform vec3 pathtraced_scattering = vec3(0.092, 0.102, 0.124);
uniform vec3 sediment_scattering = vec3(0.0);
uniform float pathtraced_scattering_anisotropy : hint_range(-0.9, 0.95) = 0.9;
uniform float pathtraced_roughness : hint_range(0.0, 1.0) = 0.02;
// Under the path tracer the slopes finer than the pixel are drawn one facet per path from their Gaussian
// (Cox and Munk 1954) instead of widening the GGX lobe, whose long tail of steep facets dimmed the grazing sea
// (docs/ideas/water.md, "Grazing sea under the path tracer"). This much GGX stays, for the sun's glint.
uniform float pathtraced_glint_roughness : hint_range(0.0, 1.0) = 0.1;
// Persistent whitecap foam (0..1) on the ocean grid, injected where the
// waves fold and fading over the node's foam_persistence (set by
// PhysXWaterSurface3D).
#ifndef WATER_NO_SOLVER
uniform sampler2D ocean_foam_tex : hint_default_black, filter_linear, repeat_enable;
#endif
// Foam albedo: fresh dense whitecaps measure about 0.5, flat across the visible (Dierssen 2019, Front. Earth Sci.
// 7:14, stage A); sRGB 0.735 is linear 0.5 (docs/ideas/water-parameters.md).
uniform vec4 foam_color : source_color = vec4(0.735, 0.735, 0.735, 0.95);
// How much fading foam breaks up into lace instead of thinning evenly
// (0 = solid sheet until it's gone).
uniform float foam_breakup : hint_range(0.0, 1.0) = 0.6;
// Size of that lace: noise cells per meter, fixed to the water.
uniform float foam_detail_scale = 1.5;
// Crisp foam (docs/ideas/water.md "Crisp foam on the open sea"): the outline a step of the amount roughened by fine
// noise, about a pixel wide (Sea of Thieves, Atlas), thin foam a sparse opaque web, the grain a light touch. 0: soft.
uniform float foam_crisp : hint_range(0.0, 1.0) = 1.0;
// The foam's thickness lights its rims (Crest's foam 3D lighting): its gradient tilts the normal as a skin this
// share of 3 cm thick.
uniform float foam_relief : hint_range(0.0, 2.0) = 0.5;
uniform float foam_grain_tilt : hint_range(0.0, 2.0) = 0.15; // how far the bubbles' domes tilt the foam's normal
// Foam streaks (Beaufort 8 and up, "foam blown in well-marked streaks along the direction of the wind"): set
// from the wind by PhysXWaterSurface3D. 0 = none; toward 1 fading foam breaks up along foam_streak_dir
// (downwind) instead of into lace, and trails downwind of the patches it leaves.
uniform float foam_streaks = 0.0;
uniform vec2 foam_streak_dir = vec2(1.0, 0.0);
// Shore foam (0..1) on the ripple grid: the foamy sheet where waves wash in
// over the shallows (set by PhysXWaterSurface3D; needs a seabed).
#ifndef WATER_NO_SOLVER
uniform sampler2D shore_foam_tex : hint_default_black, filter_linear, repeat_disable;
#endif
// Shore foam is a thin sheet, not a whitecap: fainter, finer and lacier.
uniform float shore_foam_strength : hint_range(0.0, 1.0) = 0.65;
uniform float shore_foam_breakup : hint_range(0.0, 1.0) = 0.85;
// Rock contact foam (docs/ideas/water.md "Rock contact foam"), set by PhysXWaterSurface3D from its contact map:
// r = distance to where a body stands out of the water / 8 m, g = that face's steepness, b = wash over a rock
// top under the surface.
#if defined(WATER_HAS_CONTACT_FOAM) || !defined(WATER_NO_SOLVER)
uniform sampler2D contact_foam_tex : hint_default_black, filter_linear, repeat_disable;
#endif
// Waves meeting cliffs and stacks (docs/ideas/water.md "Waves reflected off cliffs, sheltered behind stacks"), over the
// contact map: reflected off steep faces up to wave_reflection (method of images), and the lee's wave-height factor in
// the map's alpha (diffraction round the rock's edges) where wave_shelter.
uniform float wave_reflection = 0.0;
uniform bool wave_shelter = false;
uniform bool contact_foam_on = false;
uniform vec2 contact_center = vec2(0.0);
uniform float contact_extent = 96.0;
uniform float contact_foam_width = 1.2;
uniform float contact_foam_strength = 0.9;
uniform float contact_wave_height = 1.0; // the sea's significant height (m), what the wash scales by
// Churned, milky water over the shallows: tints toward shallow_color as the
// ocean fade drops off near the shore (shallow_tint 0 = off). Its alpha also
// replaces water_color's there.
uniform vec4 shallow_color : source_color = vec4(0.42, 0.66, 0.64, 0.55);
uniform float shallow_tint : hint_range(0.0, 1.0) = 0.6;
// Still-water depth in meters over the ripple domain (dry shore negative,
// pool walls deep), set by PhysXWaterSurface3D: the waterline is measured in
// real depth, independent of shallow_fade_depth.
uniform sampler2D shore_depth_tex : hint_default_white, filter_linear, repeat_disable;
// Soft contact with the shore: the surface fades out over this much water
// depth (m) at the waterline instead of meeting the sand at a hard line.
uniform float shore_edge_softness : hint_range(0.0, 0.5, 0.005) = 0.08;
// Moving waterline: how much water depth (m) the visible edge can pull back
// over. Arriving crests push it toward the sand, troughs pull it back, and
// slow ground-fixed noise keeps it irregular -- so the edge scallops with the
// waves instead of following a depth contour, but only ever goes clear where
// the water really is that thin.
uniform float swash_reach : hint_range(0.0, 1.0, 0.01) = 0.25;
// Swash and wet sand from PhysXWaterSurface3D (swash_run_up, ...): r = how
// high (m) above still water the last waves ran up, g = sand wetness.
#ifndef WATER_NO_SOLVER
uniform sampler2D swash_tex : hint_default_black, filter_linear, repeat_disable;
#endif
// Thickness (m) of the swash film over the sand -- just enough to stay above
// the ground mesh.
uniform float swash_film_thickness : hint_range(0.0, 0.2, 0.005) = 0.03;
// Fine ragged fingering of the swash edge: how much water depth (m) drifting
// small-scale noise adds or takes away there (on a 1:14 beach, 0.035 m is
// about half a meter of ragged edge).
uniform float swash_edge_breakup : hint_range(0.0, 0.2, 0.005) = 0.035;
// Size of the shore's small-scale detail -- the lace on the waterline rim,
// the fingering of the swash edge and the ragged wet-sand line, which
// foam_detail_scale doesn't reach. 1 = default; higher = finer.
uniform float shore_detail_scale : hint_range(0.1, 5.0, 0.05) = 1.0;
// Wet sand (rgb blended over the ground where the water has been, alpha the strength, fading as it dries) is the dry sand darkened, not a colour of its own: water in the pores sends light back into the grains
// (Lekner and Dorf 1988, which reproduces Angstrom's measured sand, 0.182 dry to 0.091 wet). Beach sand of dry
// albedo 0.25 to 0.45 keeps 0.53 to 0.63 of it: black blended at alpha 0.42 keeps 0.58.
uniform vec4 wet_sand_color : source_color = vec4(0.0, 0.0, 0.0, 0.42);
// Wave height (m) that pushes the waterline all the way in.
uniform float swash_wave_height = 0.3;
// Thin bright foam rim just behind the moving edge.
uniform float shore_rim_strength : hint_range(0.0, 1.0) = 0.8;
// How much the waves run at the edge (0 still water, 1 a sea): the rim is the swash's foam, so a still pool has none.
uniform float shore_wave_activity : hint_range(0.0, 1.0) = 1.0;

// Water clip capsules (docs/ideas/water.md, "Sea-cave water"; Crest's clip surface, in world space so the
// path tracer sees it too): the sea is cut where another surface owns the water, such as a sea cave's
// passage. Per capsule: its axis (a.x, a.z, b.x, b.z); its radius at a and at b (a negative radius at a cuts
// flat there instead of round: the arch, where the open sea goes on) and the other surface's weight at a and at
// b, over which the two cross-fade (raster by alpha, the path tracer per sample: water_fade_noise). Filled from the "water_clippers" group by
// PhysXWaterSurface3D.
// The capsules are a 32 x 2 texture (row 0 the axes, row 1 the radii and weights): the path tracer's materials take
// textures but not uniform arrays.
uniform int water_clip_count = 0;
uniform vec4 water_clip_bounds = vec4(0.0); // min xz, max xz round every capsule
uniform sampler2D water_clip_tex : filter_nearest, repeat_disable;

// What the vertices hand over, packed four to a vector: a phone's GPU counts vectors (28 on an Adreno 830, 15 of them the
// renderer's own), and a lone float takes a whole one.
varying vec4 v_normal_shore;
varying vec4 v_xz;
varying vec4 v_state;
#define v_world_normal v_normal_shore.xyz
// The shore swell's own crest at the vertex, as a share of its half height (0 off the shore waves, and under their
// white water): a breaker's face steepens and thins as it rises, and passes the low sun's light through its top
// (the green, lit face under the lip) as the chop's crests do.
#define v_shore_crest v_normal_shore.w
#define v_rest_xz v_xz.xy
// World xz after the chop moved the vertex.
#define v_drawn_xz v_xz.zw
#define v_foam v_state.x
// 1 on the breaking lips' sheet (vertex colour alpha 0), whose vertices are already in place.
#define v_lip v_state.y
// The roller's raise at the vertex, as a share of its cap (0 off it).
#define v_roller v_state.z
// The wave's height above still water at the vertex (m).
#define v_crest v_state.w
#if defined(BREAKER_LIP)
// xy: where the water at this point of the lip left the crest (world), zw: the way it was thrown, its length 1 at the
// crest to 2 at the jet's edge.
varying vec4 v_lip_sheet;
varying float v_lip_thick; // the sheet's thickness (m)
#endif

// The camera under water (raster; the path tracer starts its camera rays in the water instead). Set by
// PhysXWaterSurface3D while the camera is near the water: whether it is under the surface, and the light
// reaching into the water: the sun's direction once refracted, its irradiance past the surface
// (pi x energy x colour x Fresnel transmission), and the sky's radiance from above. The medium is the
// path tracer's (pathtraced_absorption, pathtraced_scattering), so both modes fog alike.
uniform bool underwater_active = false;
uniform bool underwater_camera_below = false;
uniform vec3 underwater_sun_direction = vec3(0.0, -1.0, 0.0);
uniform vec3 underwater_sun_irradiance = vec3(0.0);
uniform vec3 underwater_sky_radiance = vec3(0.0);
// How dark the thin line where the surface crosses the lens is (0 none).
uniform float underwater_meniscus : hint_range(0.0, 1.0) = 0.35;
// The waves' focusing in the light scattered toward the eye: shafts through the surface (uw_caustic_at()).
uniform bool underwater_caustic_shafts = false;
// Lamps under the water (up to four omni or spot lights, set by PhysXWaterSurface3D): position and range;
// the spot's direction of travel and the cosine of its cone (-2 for an omni light); pi x energy x colour and
// the falloff exponent (Light3D attenuation); the spot's rim exponent.
uniform int uw_lamp_count = 0;
uniform vec4 uw_lamp_pos[4];
uniform vec4 uw_lamp_dir[4];
uniform vec4 uw_lamp_color[4];
uniform float uw_lamp_rim[4];
// Raster reflections from above (water_raster_reflections.h).
)";
const char *WATER_SHADER_SRC_TAIL = R"(
#if (defined(UNDERWATER_FOG) || defined(UNDERWATER_SURFACE)) && !defined(RT)
uniform sampler2D underwater_screen : hint_screen_texture, filter_linear, repeat_disable;
uniform sampler2D underwater_depth : hint_depth_texture, filter_nearest, repeat_disable;
#endif

// Clear water (raster, seen from above; docs/ideas/water.md "Clear water you can see into"): the surface
// reads the scene behind it, along the refracted ray, and passes it through the path tracer's medium
// (pathtraced_absorption, pathtraced_scattering) as the underwater pass does, instead of blending a tint
// over it. Off: the older tint (water_color, shallow_color).
uniform bool clear_water = true;
// Screen-space reflections (raster, raster_reflections off: a cave, an interior, no sky to mirror): the mirror ray
// marched through the screen's depth (McGuire and Mara 2014; Sousa 2011's linear march with a binary refinement),
// so still water shows the walls, formations and lamps around it. Where the ray leaves the screen or meets
// nothing, the dark of the surroundings (no sky). Off: the surface carries only its lamp glints.
uniform bool screen_reflections = true;
// Caustics on what clear water shows (raster): the light-space caustics map (water_caustics_map.glsl), the
// sun's irradiance at caustics_ref_depth under the waves over a flat surface's, scales the sun's share of the
// bed's light. Set from PhysXWaterSurface3D (caustics_enabled); the path tracer finds its own.
uniform bool caustics_on = false;
#ifndef WATER_NO_SOLVER
uniform sampler2D caustics_tex : filter_linear, repeat_disable;
#endif
uniform vec3 caustics_origin = vec3(0.0);
uniform vec3 caustics_right = vec3(1.0, 0.0, 0.0);
uniform vec3 caustics_up = vec3(0.0, 0.0, 1.0);
uniform float caustics_half_extent = 1.0;
uniform float caustics_ref_depth = 2.5;
// Half the width of the water grid the map is drawn from (metres, about caustics_origin): past it the map holds no pattern.
uniform float caustics_grid_half = 1e6;
// Waves shadowing themselves (raster; the path tracer traces it): the sun's ray from each point toward the sun,
// marched over the surface's heights, is inside the water wherever it crosses a crest in front. Glitter needs
// the sun in the open, so it goes where the ray is inside; foam and wet sand are lit through the crest's water
// (Beer-Lambert over the length inside). Heightfield self-shadowing, as relief mapping's (Policarpo and
// Oliveira 2006; Tatarchuk 2006).
uniform bool wave_shadows = true;
// No higher than this (m over the surface's origin) stand the waves and ripples now, measured on the CPU, and no more than
// wake_top do the wakes add to it: a ray to the sun above them has left the water (_update_surface_top()). What shore
// waves add near a spot is baked (shore_wave_tex_c.w).
uniform float surface_top = 1e6;
uniform float wake_top = 0.0;
varying float v_wave_through;
// Crest glow (raster; the path tracer scatters through the crests itself): sunlight entering a wave's back and
// leaving through its thin crest toward the viewer, turquoise against a low sun (Atlas, GDC 2019: k H <L,-V>^4
// (0.5 - 0.5 L.N)^3). v_crest is the wave's height above still water at the vertex (m); wr_crest the single-
// scattering colour times the open water's share, set in fragment() for light().
uniform float crest_glow : hint_range(0.0, 4.0) = 1.0;
// The chop's rms height (m; the two shortest cascades, measured from their grids): the glow sits along the tops of
// the chop's high crests (1.5 to 2.5 sigma up), where they are thin enough to pass light, not over whole faces.
uniform float crest_sigma = 0.5;
varying vec3 wr_crest;
#if !defined(RT) && !defined(UNDERWATER_FOG) && !defined(UNDERWATER_SURFACE)
uniform sampler2D clear_screen : hint_screen_texture, filter_linear, repeat_disable;
uniform sampler2D clear_depth : hint_depth_texture, filter_nearest, repeat_disable;

#endif

// Flow (PhysXWaterSurface3D::current): the current in m/s past the simulated
// square, and the flow solved round the ground inside it (flow_tex, RG m/s,
// when flow_baked). The waves and foam are carried along it with two-phase
// flow (Vlachos 2010): two copies, each offset along the flow for one
// flow_period and then restarted, blended so each restarts while unseen.
#if defined(WATER_HAS_FLOW) || !defined(WATER_NO_SOLVER)
uniform sampler2D flow_tex : hint_default_black, filter_linear, repeat_disable;
#endif
uniform bool flow_baked = false;
uniform vec2 current = vec2(0.0);
uniform float flow_period = 2.0;
uniform bool flow_foam_live = false; // flow_tex is the live velocity, with flow foam in b
// Advected ripple coordinates over the simulated square (water_flow_offset.glsl): each phase's offset from plain
// flow mapping after following the live flow's real paths. Phase A in rg, B in ba (m).
uniform bool flow_advected = false;
#ifndef WATER_NO_SOLVER
uniform sampler2D flow_offset_tex : hint_default_black, filter_linear, repeat_disable;
#endif

// Plumes of rivers flowing in (RG m/s over the simulated square), added on top.
#if defined(WATER_HAS_FLOW) || !defined(WATER_NO_SOLVER)
uniform sampler2D plume_tex : hint_default_black, filter_linear, repeat_disable;
#endif
uniform bool plume_enabled = false;

vec2 flow_at(vec2 world_xz) {
	vec2 rel = world_xz - grid_center;
	vec2 a = abs(rel / ripple_domain_size);
	vec2 cuv = clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	float outside = smoothstep(0.46, 0.5, max(a.x, a.y));
#ifdef WATER_HAS_FLOW
	vec2 f = WF_FLOW_BAKED ? mix(texture(flow_tex, cuv).rg, current, outside) : current;
#else
	vec2 f = current;
#endif
#ifdef WATER_HAS_FLOW
	if (WF_PLUME_ENABLED) {
		f += texture(plume_tex, cuv).rg * (1.0 - outside);
	}
#endif
	return f;
}

float flow_hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float flow_value_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(flow_hash(i), flow_hash(i + vec2(1.0, 0.0)), u.x),
			mix(flow_hash(i + vec2(0.0, 1.0)), flow_hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

// The two phases' offsets at world_xz and the first one's weight (1 and no
// offsets in still water). Noise in the phase keeps the restarts from
// pulsing across the whole surface at once.
float flow_phases(vec2 world_xz, out vec4 r_offsets) {
	vec2 f = flow_at(world_xz);
	r_offsets = vec4(0.0);
	if (dot(f, f) < 1e-8) {
		return 1.0;
	}
	float t = water_time / max(flow_period, 0.05) + flow_value_noise(world_xz * 0.05);
	float p_a = fract(t);
	float p_b = fract(t + 0.5);
	r_offsets = f.xyxy * (vec2(p_a, p_b).xxyy - 0.5) * flow_period;
#ifdef WATER_HAS_FLOW
	if (WF_FLOW_ADVECTED) {
		vec2 rel = world_xz - grid_center;
		vec2 a = abs(rel / ripple_domain_size);
		vec4 d = solver_tex(flow_offset_tex, clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0)));
		d *= 1.0 - smoothstep(0.46, 0.5, max(a.x, a.y));
		r_offsets += d;
	}
#endif
	return 1.0 - abs(1.0 - 2.0 * p_a);
}

// Tiling and blending (Heitz and Neyret, "High-Performance By-Example Noise using a Histogram-Preserving Blending
// Operator", HPG 2018): an FFT tile repeats exactly, so the same crests, glints and whitecaps come back every tile side.
// The plane is cut into equilateral triangles (sides about 0.58 of a tile); each corner reads the tile shifted by its own
// random offset, and the three reads are blended by the barycentric weights over sqrt(sum w^2). The wave field is a sum
// of many independent waves, a Gaussian field, and that sum of independent Gaussian copies keeps its variance (the
// same wave height and slope everywhere, no washed-out seams) while no stretch of sea repeats. Offsets only, never
// rotations, so the waves keep running with the wind. The CPU twin is PhysXWaterSurface3D::_tile_blend_sample().
uniform bool tile_blend = false;
const float TB_LATTICE = 2.0; // triangle rows per tile side

vec2 tb_offset(vec2 v) {
	uvec2 q = uvec2(ivec2(v) + ivec2(32768));
	uint h = q.x * 1597334677u ^ q.y * 3812015801u;
	h = (h ^ (h >> 16u)) * 2246822519u;
	h = (h ^ (h >> 13u)) * 3266489917u;
	h ^= h >> 16u;
	return vec2(float(h & 65535u), float(h >> 16u)) * (1.0 / 65536.0);
}

// The triangle around p (in lattice units): its three corners and p's barycentric weights.
void tb_triangle(vec2 p, out vec2 v0, out vec2 v1, out vec2 v2, out vec3 w) {
	vec2 sk = vec2(p.x - p.y * 0.57735027, p.y * 1.15470054);
	vec2 b = floor(sk);
	vec2 f = sk - b;
	float z = 1.0 - f.x - f.y;
	if (z > 0.0) {
		w = vec3(z, f.y, f.x);
		v0 = b;
		v1 = b + vec2(0.0, 1.0);
		v2 = b + vec2(1.0, 0.0);
	} else {
		w = vec3(-z, 1.0 - f.y, 1.0 - f.x);
		v0 = b + vec2(1.0, 1.0);
		v1 = b + vec2(1.0, 0.0);
		v2 = b + vec2(0.0, 1.0);
	}
}

// A wave tile read at uv (tile units), tiled and blended. Every ocean texture holds zero-mean fields (heights,
// displacements, their derivatives) except the foam, which its readers clamp. Only for the finest cascade and the
// detail tile: their many short waves make copies a few metres apart independent, as the blend needs. A swell tile's
// few long waves stay correlated over the lattice, so three copies in step would raise those waves by up to sqrt(3);
// those tiles are long (hundreds of metres) and detuned against each other instead (get_wave_cascade_size()).
vec4 tb_tex(sampler2D tex, vec2 uv, bool on) {
	if (!on) {
		return texture(tex, uv);
	}
	vec2 v0;
	vec2 v1;
	vec2 v2;
	vec3 w;
	tb_triangle(uv * TB_LATTICE, v0, v1, v2, w);
	vec4 s = texture(tex, uv + tb_offset(v0)) * w.x + texture(tex, uv + tb_offset(v1)) * w.y + texture(tex, uv + tb_offset(v2)) * w.z;
	return s * inversesqrt(dot(w, w));
}

#ifndef WATER_NO_SOLVER
// A wave tile of p_domain metres read at world_xz, carried by the flow: o and w are flow_phases()'s offsets and weight,
// which every tile at one point shares.
vec4 wave_tex(sampler2D tex, vec2 p_domain, vec2 world_xz, bool tb, vec4 o, float w) {
	vec2 uv = world_xz / p_domain + 0.5; // wraps: the FFT ocean is periodic, anchored to the world
#if defined(RT)
	// One texture read in a loop over the two phases and the three corners: a hit shader holds a copy of this for every
	// place that reads the waves (docs/ideas/pt-code-size.md).
	vec4 sum = vec4(0.0);
	WF_KEEP for (int i = 0; i < 2; i++) {
		vec2 at = w >= 1.0 ? uv : uv - (i == 0 ? o.xy : o.zw) / p_domain;
		vec2 v0 = vec2(0.0);
		vec2 v1 = vec2(0.0);
		vec2 v2 = vec2(0.0);
		vec3 c = vec3(1.0, 0.0, 0.0);
		if (tb) {
			tb_triangle(at * TB_LATTICE, v0, v1, v2, c);
			c *= inversesqrt(dot(c, c));
		}
		c *= w >= 1.0 ? 1.0 : (i == 0 ? w : 1.0 - w);
		WF_KEEP for (int k = 0; k < 3; k++) {
			sum += texture(tex, tb ? at + tb_offset(k == 0 ? v0 : (k == 1 ? v1 : v2)) : at) * c[k];
			if (!tb) {
				break;
			}
		}
		if (w >= 1.0) {
			break;
		}
	}
	return sum;
#else
	if (w >= 1.0) {
		return tb_tex(tex, uv, tb);
	}
	return tb_tex(tex, uv - o.xy / p_domain, tb) * w + tb_tex(tex, uv - o.zw / p_domain, tb) * (1.0 - w);
#endif
}

// An ocean texture at world_xz.
vec4 ocean_tex(sampler2D tex, vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	return wave_tex(tex, ocean_domain_size, world_xz, tile_blend, o, w);
}

// Tiling and blending on a cascade: the detail tile; not the swell cascades.
bool cascade_blends(vec2 p_domain) {
	return tile_blend && p_domain.x < ocean_domain_size.x * 1.01;
}

// The same for a larger cascade's tile.
vec4 cascade_tex(sampler2D tex, vec2 domain, vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	return wave_tex(tex, domain, world_xz, cascade_blends(domain), o, w);
}
#endif

// All cascades summed (heights, displacements and their derivatives add; foam is the most of any).
vec4 ocean_height_all_inc(vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	vec4 v = wave_tex(ocean_height_tex, ocean_domain_size, world_xz, tile_blend, o, w);
	if (wave_cascade_count > 1) {
		v += wave_tex(cascade_height_1, cascade_domain_1, world_xz, cascade_blends(cascade_domain_1), o, w);
	}
	if (wave_cascade_count > 2) {
		v += wave_tex(cascade_height_2, cascade_domain_2, world_xz, cascade_blends(cascade_domain_2), o, w);
	}
	if (wave_cascade_count > 3) {
		v += wave_tex(cascade_height_3, cascade_domain_3, world_xz, cascade_blends(cascade_domain_3), o, w);
	}
	return v;
}

vec4 ocean_disp_all_inc(vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	vec4 v = wave_tex(ocean_disp_tex, ocean_domain_size, world_xz, tile_blend, o, w);
	if (wave_cascade_count > 1) {
		v += wave_tex(cascade_disp_1, cascade_domain_1, world_xz, cascade_blends(cascade_domain_1), o, w);
	}
	if (wave_cascade_count > 2) {
		v += wave_tex(cascade_disp_2, cascade_domain_2, world_xz, cascade_blends(cascade_domain_2), o, w);
	}
	if (wave_cascade_count > 3) {
		v += wave_tex(cascade_disp_3, cascade_domain_3, world_xz, cascade_blends(cascade_domain_3), o, w);
	}
	return v;
}

vec4 ocean_deriv_all_inc(vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	vec4 v = wave_tex(ocean_deriv_tex, ocean_domain_size, world_xz, tile_blend, o, w);
	if (wave_cascade_count > 1) {
		v += wave_tex(cascade_deriv_1, cascade_domain_1, world_xz, cascade_blends(cascade_domain_1), o, w);
	}
	if (wave_cascade_count > 2) {
		v += wave_tex(cascade_deriv_2, cascade_domain_2, world_xz, cascade_blends(cascade_domain_2), o, w);
	}
	if (wave_cascade_count > 3) {
		v += wave_tex(cascade_deriv_3, cascade_domain_3, world_xz, cascade_blends(cascade_domain_3), o, w);
	}
	return v;
}

// The cascades' summed derivatives (as ocean_deriv_all), and the same with each band weighted by the share of it
// a pixel of this footprint (m) shows (in log k, where the slope variance lies evenly; waves longer than two
// footprints), with the hidden bands' slope variance in r_hidden.
// The pixel's longer side on the water (m), along the view at grazing angles. The path tracer has no
// derivatives (its fwidth is a token epsilon), so there it is the camera pixel's cone at the point's distance
// stretched by the grazing angle, as the raster's fwidth measures it: without it the far sea under path tracing
// carried every wave in the normal on rings metres apart, and at a grazing view those facets sent the rays
// down into the water or into the next wave, a black band toward the horizon where raster shows the sky's sheen
// (filtered far sea: Bruneton, Neyret and Holzschuch 2010, as raster does).
// PCG output permutation (Jarzynski and Olano 2020), for the path tracer's per-path facet draw.
uint water_rt_hash(uint p_v) {
	uint state = p_v * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

float water_pixel_footprint(vec2 p_xz, vec3 p_world, vec3 p_camera, mat4 p_projection, vec2 p_viewport) {
#if defined(RT)
	vec3 to = p_world - p_camera;
	float d = length(to);
	float pixel = 2.0 / max(abs(p_projection[1][1]) * p_viewport.y, 1.0);
	return max(d * pixel / max(abs(to.y) / max(d, 1e-4), 0.02), 1e-5);
#else
	vec2 fw = fwidth(p_xz);
	return max(max(fw.x, fw.y), 1e-5);
#endif
}

float far_shown(int i, float footprint) {
	float lo = cascade_k_lo[i];
	float hi = cascade_k_hi[i];
	float shown = hi > lo * 1.0001 ? clamp(log(PI / (2.0 * footprint) / lo) / log(hi / lo), 0.0, 1.0) : 1.0;
	return mix(1.0, shown, far_filter);
}

vec4 ocean_deriv_filtered_inc(vec2 world_xz, float footprint, out vec4 r_all, out float r_hidden) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	vec4 d0 = wave_tex(ocean_deriv_tex, ocean_domain_size, world_xz, tile_blend, o, w);
	float s0 = far_shown(0, footprint);
	r_all = d0;
	vec4 f = d0 * s0;
	r_hidden = cascade_variance.x * (1.0 - s0);
	if (wave_cascade_count > 1) {
		vec4 d = wave_tex(cascade_deriv_1, cascade_domain_1, world_xz, cascade_blends(cascade_domain_1), o, w);
		float sh = far_shown(1, footprint);
		r_all += d;
		f += d * sh;
		r_hidden += cascade_variance.y * (1.0 - sh);
	}
	if (wave_cascade_count > 2) {
		vec4 d = wave_tex(cascade_deriv_2, cascade_domain_2, world_xz, cascade_blends(cascade_domain_2), o, w);
		float sh = far_shown(2, footprint);
		r_all += d;
		f += d * sh;
		r_hidden += cascade_variance.z * (1.0 - sh);
	}
	if (wave_cascade_count > 3) {
		vec4 d = wave_tex(cascade_deriv_3, cascade_domain_3, world_xz, cascade_blends(cascade_domain_3), o, w);
		float sh = far_shown(3, footprint);
		r_all += d;
		f += d * sh;
		r_hidden += cascade_variance.w * (1.0 - sh);
	}
	r_hidden *= far_filter;
	return f;
}

// The waves reflected off a steep face nearby (method of images: for a straight reflecting wall the reflected field is
// the incident one mirrored across it, so the surface reads the sea at its mirror image behind the face; heights
// double at the face, the motion into it cancels). Its share kr (0 where none): wave_reflection on a vertical face,
// eased off over the half of the contact map's 16 m nearest its reach, and r_m the mirror point, r_n the face's normal
// (out into the water).
float reflect_at(vec2 world_xz, out vec2 r_m, out vec2 r_n) {
	r_m = world_xz;
	r_n = vec2(0.0);
	if (!WF_CONTACT_FOAM_ON || wave_reflection <= 0.0) {
		return 0.0;
	}
#ifdef WATER_HAS_CONTACT_FOAM
	vec2 uv = (world_xz - contact_center) / contact_extent + 0.5;
	vec2 edge = min(uv, 1.0 - uv);
	float inside = smoothstep(0.0, 0.05, min(edge.x, edge.y));
	if (inside <= 0.0) {
		return 0.0;
	}
	vec4 c = textureLod(contact_foam_tex, uv, 0.0);
	float d = c.r * 16.0;
	float kr = wave_reflection * smoothstep(0.5, 0.9, c.g) * (1.0 - smoothstep(8.0, 16.0, d)) * smoothstep(0.02, 0.1, d) * inside;
	if (kr <= 0.0) {
		return 0.0;
	}
	vec2 texel = vec2(1.0) / vec2(textureSize(contact_foam_tex, 0));
	vec2 g = vec2(textureLod(contact_foam_tex, uv + vec2(texel.x, 0.0), 0.0).r - textureLod(contact_foam_tex, uv - vec2(texel.x, 0.0), 0.0).r,
			textureLod(contact_foam_tex, uv + vec2(0.0, texel.y), 0.0).r - textureLod(contact_foam_tex, uv - vec2(0.0, texel.y), 0.0).r);
	if (dot(g, g) < 1e-10) {
		return 0.0;
	}
	r_n = normalize(g);
	r_m = world_xz - r_n * (2.0 * d);
	return kr;
#else
	return 0.0;
#endif
}

// Mirrored across the face (R = I - 2 n n^T): a horizontal vector, and the displacement's symmetric Jacobian
// J = [[a, c], [c, b]] (a = dDx/dx, b = dDz/dz, c = dDx/dz) as R J R.
vec2 mirror_vec(vec2 v, vec2 n) {
	return v - 2.0 * dot(v, n) * n;
}

vec3 mirror_jacobian(float a, float b, float c, vec2 n) {
	mat2 r = mat2(1.0) - 2.0 * mat2(vec2(n.x * n.x, n.x * n.y), vec2(n.x * n.y, n.y * n.y));
	mat2 j = r * mat2(vec2(a, c), vec2(c, b)) * r;
	return vec3(j[0][0], j[1][1], j[1][0]);
}

vec4 ocean_height_all(vec2 world_xz) {
	// The point and its mirror image through one call (compilers inline each).
	vec4 v = vec4(0.0);
	vec2 at = world_xz;
	vec2 n;
	float kr = 0.0;
	WF_KEEP for (int k = 0; k < 2; k++) {
		vec4 h = ocean_height_all_inc(at);
		if (k == 0) {
			v = h;
			kr = reflect_at(world_xz, at, n);
			if (kr <= 0.0) {
				break;
			}
		} else {
			v.r += kr * h.r;
		}
	}
	return v;
}

vec4 ocean_disp_all(vec2 world_xz) {
	vec4 v = vec4(0.0);
	vec2 at = world_xz;
	vec2 n;
	float kr = 0.0;
	WF_KEEP for (int k = 0; k < 2; k++) {
		vec4 d = ocean_disp_all_inc(at);
		if (k == 0) {
			v = d;
			kr = reflect_at(world_xz, at, n);
			if (kr <= 0.0) {
				break;
			}
		} else {
			vec4 jm = ocean_deriv_all_inc(at);
			vec3 j = mirror_jacobian(jm.z, jm.w, d.b, n);
			v.rg += kr * mirror_vec(d.rg, n);
			v.b += kr * j.z;
		}
	}
	return v;
}

vec4 ocean_deriv_all(vec2 world_xz) {
	vec4 v = vec4(0.0);
	vec2 at = world_xz;
	vec2 n;
	float kr = 0.0;
	WF_KEEP for (int k = 0; k < 2; k++) {
		vec4 d = ocean_deriv_all_inc(at);
		if (k == 0) {
			v = d;
			kr = reflect_at(world_xz, at, n);
			if (kr <= 0.0) {
				break;
			}
		} else {
			vec3 j = mirror_jacobian(d.z, d.w, ocean_disp_all_inc(at).b, n);
			v.xy += kr * mirror_vec(d.xy, n);
			v.zw += kr * j.xy;
		}
	}
	return v;
}

vec4 ocean_deriv_filtered(vec2 world_xz, float footprint, out vec4 r_all, out float r_hidden) {
	vec4 f = vec4(0.0);
	r_all = vec4(0.0);
	r_hidden = 0.0;
	vec2 at = world_xz;
	vec2 n;
	float kr = 0.0;
	WF_KEEP for (int k = 0; k < 2; k++) {
		vec4 all_k;
		float hidden_k;
		vec4 f_k = ocean_deriv_filtered_inc(at, footprint, all_k, hidden_k);
		if (k == 0) {
			f = f_k;
			r_all = all_k;
			r_hidden = hidden_k;
			kr = reflect_at(world_xz, at, n);
			if (kr <= 0.0) {
				break;
			}
		} else {
			float c_m = ocean_disp_all_inc(at).b;
			vec3 jf = mirror_jacobian(f_k.z, f_k.w, c_m, n);
			vec3 ja = mirror_jacobian(all_k.z, all_k.w, c_m, n);
			f.xy += kr * mirror_vec(f_k.xy, n);
			f.zw += kr * jf.xy;
			r_all.xy += kr * mirror_vec(all_k.xy, n);
			r_all.zw += kr * ja.xy;
			// The reflected waves' hidden slopes add their variance.
			r_hidden += kr * kr * hidden_k;
		}
	}
	return f;
}

float ocean_foam_all(vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	float f = wave_tex(ocean_foam_tex, ocean_domain_size, world_xz, tile_blend, o, w).r;
	if (wave_cascade_count > 1) {
		f = max(f, wave_tex(cascade_foam_1, cascade_domain_1, world_xz, cascade_blends(cascade_domain_1), o, w).r);
	}
	if (wave_cascade_count > 2) {
		f = max(f, wave_tex(cascade_foam_2, cascade_domain_2, world_xz, cascade_blends(cascade_domain_2), o, w).r);
	}
	if (wave_cascade_count > 3) {
		f = max(f, wave_tex(cascade_foam_3, cascade_domain_3, world_xz, cascade_blends(cascade_domain_3), o, w).r);
	}
	return min(f, 1.0); // (tiling and blending can lift a whitecap past 1)
}

// Offset of the surface point that rests at world_xz: (dx, height, dz).
// One wake grid's height (x) and foam (y) at world_xz, faded out toward its edges.
vec2 wake_one(sampler2D tex, vec4 rect, vec2 world_xz) {
	if (rect.z <= 0.0) {
		return vec2(0.0);
	}
	vec2 uv = (world_xz - rect.xy) / rect.z;
	float edge = min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y));
	if (edge <= 0.0) {
		return vec2(0.0);
	}
	// Optionally fade out over the shore ripple grid (where a floater's own
	// ripples can take over).
	vec2 from_center = abs((world_xz - grid_center) / ripple_domain_size);
	float outside = smoothstep(0.46, 0.5, max(from_center.x, from_center.y));
	vec4 t = texture(tex, uv); // height, hull foam, propeller foam
	return vec2(t.r, t.g + t.b) * smoothstep(0.0, 0.1, edge) * mix(1.0, outside, rect.w);
}

// The grid's fields (still-water depth, shore foam, swash, ripple height) read with a cubic B-spline instead of the
// bilinear filter: four bilinear taps (Sigg and Hadwiger 2005, GPU Gems 2 ch. 20). Bilinear is continuous but its
// slope jumps at every cell border, so a field of 25 cm cells (a 48 m sea on a 192 grid) drew as blurred squares
// wherever the fields set a threshold, a tint or a normal; the B-spline is smooth in value and slope.
vec4 grid_bspline(sampler2D p_tex, vec2 p_uv) {
	vec2 sz = vec2(textureSize(p_tex, 0));
	vec2 p = p_uv * sz - 0.5;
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
	vec2 h0 = (i - 0.5 + w1 / g0) / sz;
	vec2 h1 = (i + 1.5 + w3 / g1) / sz;
	return g0.y * (g0.x * textureLod(p_tex, vec2(h0.x, h0.y), 0.0) + g1.x * textureLod(p_tex, vec2(h1.x, h0.y), 0.0)) +
			g1.y * (g0.x * textureLod(p_tex, vec2(h0.x, h1.y), 0.0) + g1.x * textureLod(p_tex, vec2(h1.x, h1.y), 0.0));
}

// A baked grid (still-water depth, shore waves), smooth between its cells.
vec4 grid_baked(sampler2D p_tex, vec2 p_uv) {
#if CURRENT_RENDERER == RENDERER_MOBILE && !defined(RT)
	return textureLod(p_tex, p_uv, 0.0); // smoothed beforehand, on a finer grid (WaterSolver::smooth_grid())
#else
	return grid_bspline(p_tex, p_uv);
#endif
}

#if CURRENT_RENDERER == RENDERER_MOBILE && !defined(RT)
// A phone's graphics processor reloads a program longer than its instruction cache (docs/ideas/water.md).
#define WATER_SHORT_PIXEL

// The slope of grid_bspline()'s red per unit of uv, from the spline's own derivative: eight taps, where differences of the
// height take sixteen.
vec2 grid_bspline_slope(sampler2D p_tex, vec2 p_uv) {
	vec2 sz = vec2(textureSize(p_tex, 0));
	vec2 p = p_uv * sz - 0.5;
	vec2 i = floor(p);
	vec2 f = p - i;
	vec2 f2 = f * f;
	vec2 f3 = f2 * f;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g1 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0 + w3;
	vec2 g0 = 1.0 - g1;
	vec2 h0 = (i - 0.5 + w1 / g0) / sz;
	vec2 h1 = (i + 1.5 + w3 / g1) / sz;
	// The four weights' derivatives, the first two negative: each pair is one tap again, and both add up to d.
	vec2 a1 = 2.0 * f - 1.5 * f2;
	vec2 a3 = 0.5 * f2;
	vec2 d = 0.5 + f - f2;
	vec2 k0 = (i - 0.5 + a1 / d) / sz;
	vec2 k1 = (i + 1.5 + a3 / d) / sz;
	float x = g0.y * (textureLod(p_tex, vec2(k1.x, h0.y), 0.0).r - textureLod(p_tex, vec2(k0.x, h0.y), 0.0).r) + g1.y * (textureLod(p_tex, vec2(k1.x, h1.y), 0.0).r - textureLod(p_tex, vec2(k0.x, h1.y), 0.0).r);
	float y = g0.x * (textureLod(p_tex, vec2(h0.x, k1.y), 0.0).r - textureLod(p_tex, vec2(h0.x, k0.y), 0.0).r) + g1.x * (textureLod(p_tex, vec2(h1.x, k1.y), 0.0).r - textureLod(p_tex, vec2(h1.x, k0.y), 0.0).r);
	return vec2(x, y) * d * sz;
}
#endif

// 0 inside the simulated square .. 1 past it -- only with open_sea_beyond (else the edge carries on outward).
float beyond_w(vec2 world_xz) {
	vec2 a = abs((world_xz - grid_center) / ripple_domain_size);
	return open_sea_beyond ? smoothstep(0.46, 0.5, max(a.x, a.y)) : 0.0;
}

// The ocean chop multiplier / the still-water depth at world_xz (cuv_r = its clamped ripple UV): open, deep sea past
// the square with open_sea_beyond.
// The lee behind cliffs and stacks (the contact map's alpha, 1 in the open): the waves' height there.
float lee_at(vec2 world_xz) {
	if (!WF_CONTACT_FOAM_ON || !wave_shelter) {
		return 1.0;
	}
#ifdef WATER_HAS_CONTACT_FOAM
	vec2 uv = (world_xz - contact_center) / contact_extent + 0.5;
	vec2 edge = min(uv, 1.0 - uv);
	float inside = smoothstep(0.0, 0.05, min(edge.x, edge.y));
	if (inside <= 0.0) {
		return 1.0;
	}
	return mix(1.0, textureLod(contact_foam_tex, uv, 0.0).a, inside);
#else
	return 1.0;
#endif
}

float fade_r(vec2 world_xz, vec2 cuv_r) {
#ifdef WATER_NO_SOLVER
	float fade = texture(shore_depth_tex, cuv_r).g; // both from the CPU, in one texture
#else
	float fade = texture(ocean_fade_tex, cuv_r).r;
#endif
	return mix(fade, 1.0, beyond_w(world_xz)) * lee_at(world_xz);
}

// The ground at the terrain's own detail where it was baked (shore_ground_tex, heights relative to the surface's
// origin): the still-water depth over it, so the waterline follows the real shore and not the solver's coarse cells
// (a 16 m cell whose centre stood on a bar drew a whole shallow bay as dry sand).
uniform bool shore_ground_on = false;
uniform bool rt_full_anyhit = false; // the path tracer's any-hit runs the whole shoreline test everywhere (timing only)
#if defined(WATER_HAS_SHORE_GROUND) || !defined(WATER_NO_SOLVER)
uniform sampler2D shore_ground_tex : filter_linear, repeat_disable;
#endif
uniform vec4 shore_ground_rect = vec4(0.0, 0.0, 1.0, 1.0);

float depth_r(vec2 world_xz, vec2 cuv_r) {
	float d = grid_baked(shore_depth_tex, cuv_r).r;
#ifdef WATER_HAS_SHORE_GROUND
	if (WF_SHORE_GROUND_ON) {
		// The four samples round the point, as _shore_ground_at() reads them on the CPU: none past the ground (a
		// 1e5 sentinel). The texture's own bilinear filter blended the sentinel into the ground beside it, so the
		// last tenth of a texel before the generated ground ended read a ground thousands of metres up (dry sand).
		vec2 gsz = vec2(textureSize(shore_ground_tex, 0));
		vec2 gp = (world_xz - shore_ground_rect.xy) / shore_ground_rect.zw * gsz - 0.5;
		if (all(greaterThanEqual(gp, vec2(0.0))) && all(lessThanEqual(gp, gsz - 1.0))) {
			ivec2 g0 = min(ivec2(gp), ivec2(gsz) - 2);
			vec2 gf = gp - vec2(g0);
			float ga = texelFetch(shore_ground_tex, g0, 0).r;
			float gb = texelFetch(shore_ground_tex, g0 + ivec2(1, 0), 0).r;
			float gc = texelFetch(shore_ground_tex, g0 + ivec2(0, 1), 0).r;
			float gd = texelFetch(shore_ground_tex, g0 + ivec2(1, 1), 0).r;
			if (max(max(ga, gb), max(gc, gd)) < 1.0e4) {
				d = water_level - mix(mix(ga, gb, gf.x), mix(gc, gd, gf.x), gf.y);
			}
		}
	}
#endif
	return mix(d, 1000.0, beyond_w(world_xz));
}

// All wakes at world_xz, everywhere (inside the shore ripple grid too).
vec2 wake_sample(vec2 world_xz) {
#ifdef WATER_NO_SOLVER
	return vec2(0.0);
#else
	vec2 w = wake_one(wake_height_0, wake_rect_0, world_xz) + wake_one(wake_height_1, wake_rect_1, world_xz)
			+ wake_one(wake_height_2, wake_rect_2, world_xz) + wake_one(wake_height_3, wake_rect_3, world_xz);
	if (w == vec2(0.0)) {
		return w; // no wake here: the depth isn't needed (the normal asks four times a pixel)
	}
	// Not over dry sand: the wake dies out over the last 30 cm of depth.
	vec2 cuv_r = clamp((world_xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	return w * smoothstep(0.0, 0.3, depth_r(world_xz, cuv_r));
#endif
}

bool in_wake_rect(vec4 rect, vec2 world_xz) {
	return rect.z > 0.0 && all(greaterThan(world_xz, rect.xy)) && all(lessThan(world_xz, rect.xy + rect.z));
}

bool in_wake(vec2 world_xz) {
	return in_wake_rect(wake_rect_0, world_xz) || in_wake_rect(wake_rect_1, world_xz) || in_wake_rect(wake_rect_2, world_xz) || in_wake_rect(wake_rect_3, world_xz);
}

float wake_height(vec2 world_xz) {
	return wake_sample(world_xz).x;
}

// Foam the wakes churned in (bow wave, propeller wash, breaking wake waves).
float wake_foam(vec2 world_xz) {
	return min(wake_sample(world_xz).y, 1.0);
}

// Shore waves (shore_wave() below). Each train is a trochoid riding its refracted phase; where its height reaches the
// breaker limit (0.78 of the depth) the front steepens (the profile is skewed
// shoreward) and the crest and the water behind it turn white. Heights vary
// slowly along the crests, so the waves come in sets with calmer gaps.
// A breaking wave's front: the phase u (crest at the back fraction b of the
// period) remapped so the back takes 2 pi b of phase and the front face the
// rest; b near 1 gives a bore-like face about as wide as the wave is high,
// steep enough for the lip to overhang it. r_dps = d(ps)/du.
float shore_front_warp(float u, float b, out float r_dps) {
	float uw = u - 6.28318530718 * floor((u + 3.14159265359) / 6.28318530718);
	float uc = 3.14159265359 * (2.0 * b - 1.0);
	if (uw < uc) {
		r_dps = 0.5 / b;
		return -3.14159265359 + (uw + 3.14159265359) * r_dps;
	}
	r_dps = 0.5 / (1.0 - b);
	return (uw - uc) * r_dps;
}

// Each wave's own height (docs/ideas/water.md "Each wave breaks at its own place"): the envelope of a
// narrow-band sea, five close frequencies around the train's (Longuet-Higgins 1952, 1984), as a function of the
// wave count th / 2 pi, which travels with the crests. Its mean square is 1, so the individual heights are
// Rayleigh distributed with the train's height as their rms (the energy is unchanged), and they come in
// sets of about five bigger waves every twelve or so. Train i takes its own phases.
float shore_wave_set(float th, float train) {
	float x = th * 0.159154943;
	vec2 s = vec2(0.0);
	s += vec2(cos(-0.446 * x + 0.0 + 1.7 * train), sin(-0.446 * x + 0.0 + 1.7 * train));
	s += vec2(cos(-0.207 * x + 2.1 + 3.1 * train), sin(-0.207 * x + 2.1 + 3.1 * train));
	s += vec2(cos(0.025 * x + 4.4 + 0.7 * train), sin(0.025 * x + 4.4 + 0.7 * train));
	s += vec2(cos(0.295 * x + 1.3 + 2.3 * train), sin(0.295 * x + 1.3 + 2.3 * train));
	s += vec2(cos(0.490 * x + 5.6 + 4.9 * train), sin(0.490 * x + 5.6 + 4.9 * train));
	return mix(1.0, length(s) * 0.4472136, shore_groups);
}

// The baked height and stage are the train's (rms) wave; one of r times its height shoals to r times the
// unbroken height, breaks where that reaches the breaker index (stage r times the baked one) and is then held
// at the breaker height. Dry cells (stage 3) stay dry.
void shore_per_wave(float r, inout float height, inout float stage) {
	float sb = stage;
	if (sb < 2.99) {
		height *= min(r * sb, 1.0) / max(min(sb, 1.0), 1e-3);
		stage = r * sb;
	}
}

// One train of shore waves round a spot: all that changes slowly along the wave (its height, how far it is past its
// break point, the shape of its front). Only the phase th changes over a few metres, so what looks at the wave in several
// places near one spot (the normal's differences, the foam's, the march to the sun) works this out once
// (shore_trains()) and reads the wave at each phase (shore_profile()).
struct ShoreTrain {
	float th; // the phase at the spot
	float height; // the train's own height there, before this wave's share of its set
	float amp; // 0: no wave
	float k;
	vec2 g; // the phase's gradient
	float brk;
	float vary;
	float steep;
	float drop_w;
	float skew;
	float front;
	float q;
	float hor;
};

ShoreTrain shore_train(int i, vec2 world_xz, vec4 a, vec4 b, vec4 c, float depth, float vary, float inside) {
	ShoreTrain t;
	t.height = i == 0 ? a.y : a.w;
	t.g = i == 0 ? b.xy : b.zw;
	float om = i == 0 ? shore_wave_omega.x : shore_wave_omega.y;
	t.th = (i == 0 ? a.x : a.z) - om * water_time;
	t.k = max(length(t.g), 1e-5);
	t.vary = vary;
	// This wave's height: bigger ones break further out, smaller ones later.
	float r = shore_wave_set(t.th, float(i));
	float height = t.height;
	float stage_raw = i == 0 ? c.x : c.y;
	shore_per_wave(r, height, stage_raw);
	// Plunging or spilling, from the surf similarity number (Battjes 1974):
	// spilling below about 0.5, plunging up to about 3.3, surging beyond.
	// A bigger wave is steeper offshore, so it plunges less (xi goes as 1 / sqrt(H0)).
	float xi = c.z * inversesqrt(max(r, 0.05));
	float plunging = smoothstep(0.35, 0.6, xi) * (1.0 - smoothstep(2.6, 3.3, xi)) * shore_curl;
	t.brk = smoothstep(0.8, 0.98, height / max(BREAKER * depth, 1e-3));
	t.amp = t.height <= 1e-4 || t.k <= 1e-5 ? 0.0 : 0.5 * height * vary * inside;
	// The plunging breaker through the surf zone (the stage is how far the
	// wave is past its break point): the face steepens while the lip is
	// thrown (a separate sheet, built on the CPU along the crests), the
	// water ahead drops where it lands, and the wave runs on as a bore.
	float stage = clamp((stage_raw - 0.95) / 1.0, 0.0, 1.0);
	float throw_w = plunging * vary * smoothstep(0.0, 0.45, stage) * (1.0 - smoothstep(0.7, 1.0, stage));
	t.drop_w = plunging * vary * smoothstep(0.3, 0.75, stage) * (1.0 - smoothstep(0.8, 1.0, stage));
	t.skew = min(0.6 * t.brk + 0.3 * throw_w, 0.92);
	// Plunging: the face steepens to about 1.5 wave heights wide (half
	// that steep again as a bore), so the lip has room to curl over it.
	t.steep = plunging * vary * smoothstep(0.0, 0.3, stage) * (1.0 - 0.5 * smoothstep(0.8, 1.0, stage));
	t.front = mix(0.5, clamp(t.k * 3.0 * t.amp / 6.28318530718, 0.02, 0.5), clamp(t.steep, 0.0, 1.0));
	// Breaking waves in shallow water have sharp crests and long, flat
	// troughs (as cnoidal waves): ((1 + cos) / 2)^q, kept zero-mean
	// (1 / sqrt(pi (q + 1/4)) is the mean to within half a percent).
	t.q = 1.0 + 1.5 * t.brk;
	t.hor = min(t.amp, 0.8 / t.k) * 0.8;
	return t;
}

// The wave at phase th: its height (x) and how far the water sways ahead along it (y).
vec2 shore_profile(ShoreTrain t, float th) {
	float dps;
	float ps = shore_front_warp(th - t.skew * cos(th), 1.0 - t.front, dps);
	float base = max(0.5 + 0.5 * cos(ps), 0.0);
	float eta = t.amp * 2.0 * (pow(base, t.q) - inversesqrt(3.14159265359 * (t.q + 0.25)));
	// Phase from the crest, -pi..pi, positive on the shoreward face.
	float pc = ps - 6.28318530718 * floor((ps + 3.14159265359) / 6.28318530718);
	// x * x, not pow(x, 2.0): GLSL leaves pow undefined for a negative base
	// (NaN on some drivers, which the BLAS turns into fans of long triangles).
	float drop_x = (pc - 0.35) / 0.35;
	eta -= 1.6 * t.amp * t.drop_w * exp(-drop_x * drop_x);
	return vec2(eta, -t.hor * sin(ps));
}

// The white water of train i at world_xz, where its phase is th.
float shore_train_white(ShoreTrain t, int i, vec2 world_xz, float th) {
	float brk = t.brk;
	float skew = t.skew;
	float front = t.front;
	float steep = t.steep;
	vec2 dir = t.g / t.k;
	float dps;
	float ps = shore_front_warp(th - skew * cos(th), 1.0 - front, dps);
	float pc = ps - 6.28318530718 * floor((ps + 3.14159265359) / 6.28318530718);
	float lip_x = (pc - 0.2) / 0.45;
	float lip = exp(-lip_x * lip_x);
	float r_white = 0.0;
	// White water: the breaking crest, and the bore's foam trailing behind it.
	// Counted back from the crest, which a steep front puts well ahead of the phase's zero: counted from there, the
	// foam began in a hard line half a wave behind the bore, with clear water between.
	float crest_u = 3.14159265359 * (1.0 - 2.0 * front);
	float behind = fract((crest_u - (th - skew * cos(th))) / 6.28318530718);
	// A breaker spills in sections along its crest (each a few metres to tens of metres, from where the crest
	// first peaks), not as one even white line down the beach; the bore's foam behind thins in patches, so it
	// opens into lace rather than trailing as a smooth band.
	float sect = flow_value_noise(world_xz * 0.09 + vec2(float(i) * 7.3, 0.0)) * 0.65 + flow_value_noise(world_xz * 0.31 - vec2(0.0, float(i) * 3.1)) * 0.35;
	float spill = mix(0.3, 1.0, smoothstep(0.3, 0.62, sect));
	float trail = 0.7 * exp(-behind * mix(5.0, 3.0, clamp(steep, 0.0, 1.0))) * mix(0.45, 1.0, smoothstep(0.3, 0.65, wf_fbm(world_xz * 0.45 + 2.7, WF_TABLE)));
	// The roller on the crest is torn too: its turbulence leaves dark streaks of clear water running with the
	// wave (a metre or so across, several long), so even fresh white water opens in places rather than
	// reading as an even white band from a few tens of metres.
	// Only in patches along the crest. Each streak is a blob of noise drawn out along the wave, summed from value
	// noise on three lattices turned against each other and warped at the scale of the streaks, so its outline
	// wanders and no edge runs along a lattice: one lattice's threshold tore the band into blocks with edges along
	// and across the wave (a comb of short parallel bars), and contour lines of it into an even hatching.
	vec2 rq = vec2(dot(world_xz, dir) * 0.25, dot(world_xz, vec2(-dir.y, dir.x)) * 0.7);
	rq += 2.4 * (vec2(wf_fbm(world_xz * 0.09 + vec2(2.3, float(i) * 4.7), WF_TABLE), wf_fbm(world_xz * 0.09 - vec2(float(i) * 3.3, 7.9), WF_TABLE)) - 0.5);
	rq += vec2(float(i) * 5.1, 1.3);
	float rn = 0.36 * wf_noise(rq) + 0.36 * wf_noise(wf_rot(rq) * 1.17 + 5.3) + 0.28 * wf_noise(wf_rot(wf_rot(rq)) * 2.6 - 2.1);
	float torn = smoothstep(0.35, 0.65, wf_fbm(world_xz * 0.07 + vec2(float(i) * 9.1, 6.2), WF_TABLE));
	// Only past about 15 m from the camera (as foam_at_with's view_dist): nearer, the foam's own holes and
	// lace are resolved, and streaks cut in its amount meet the crisp edge as hard straight bars.
	vec2 rel_c = world_xz - grid_center;
	float rip_far = smoothstep(12.0, 25.0, length(mesh_open ? rel_c - mesh_offset : rel_c));
	float rip = 1.0 - 0.6 * rip_far * torn * smoothstep(0.58, 0.68, rn);
	r_white = max(r_white, brk * t.vary * spill * max(rip * smoothstep(0.35, 0.95, cos(ps)), trail));
	// The lip turns white as it falls, and the plunge throws up a splash.
	r_white = max(r_white, t.drop_w * lip);
	return r_white;
}

// Both trains round world_xz; false where there are no shore waves (and the trains are flat).
bool shore_trains(vec2 world_xz, out ShoreTrain r_first, out ShoreTrain r_second) {
	r_first.th = 0.0;
	r_first.height = 0.0;
	r_first.amp = 0.0;
	r_first.k = 1.0;
	r_first.g = vec2(1.0, 0.0);
	r_first.brk = 0.0;
	r_first.vary = 0.0;
	r_first.steep = 0.0;
	r_first.drop_w = 0.0;
	r_first.skew = 0.0;
	r_first.front = 0.5;
	r_first.q = 1.0;
	r_first.hor = 0.0;
	r_second = r_first;
#ifdef WATER_HAS_SHORE_WAVES
	if (!WF_SHORE_WAVES_ENABLED) {
		return false;
	}
	vec2 rel = world_xz - grid_center;
	vec2 cuv_r = clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	vec2 a_c = abs(rel / ripple_domain_size);
	float inside = 1.0 - smoothstep(0.46, 0.5, max(a_c.x, a_c.y));
	if (inside <= 0.0) {
		return false;
	}
	// Smooth (cubic B-spline) across the grid's cells: bilinear, every threshold on them (where a wave breaks, its
	// stage, its white water) turned at the cell borders, so the surf's foam showed the grid as rows of short
	// straight bars along both axes.
	vec4 a = grid_baked(shore_wave_tex_a, cuv_r);
	if (max(a.y, a.w) <= 1e-4) {
		return false; // neither train below adds anything
	}
	vec4 b = grid_baked(shore_wave_tex_b, cuv_r);
	vec4 c = grid_baked(shore_wave_tex_c, cuv_r);
	float depth = max(depth_r(world_xz, cuv_r), 0.0);
	float vary = 0.55 + 0.45 * flow_value_noise(world_xz * 0.04 + vec2(water_time * 0.03, 0.0));
	r_first = shore_train(0, world_xz, a, b, c, depth, vary, inside);
	r_second = shore_train(1, world_xz, a, b, c, depth, vary, inside);
	return true;
#else
	return false;
#endif
}

// The breaking crests' white water at world_xz + off, a small step from where the trains were taken.
float shore_trains_white(ShoreTrain first, ShoreTrain second, vec2 world_xz, vec2 off) {
	float white = 0.0;
	for (int i = 0; i < 2; i++) {
		ShoreTrain t = i == 0 ? first : second;
		if (t.amp > 0.0 && (t.brk > 0.0 || t.drop_w > 0.0)) {
			white = max(white, shore_train_white(t, i, world_xz + off, t.th + dot(t.g, off)));
		}
	}
	return white;
}

// (dx, eta, dz) of both trains at the phases given.
vec3 shore_offset(ShoreTrain first, ShoreTrain second, float th_first, float th_second) {
	vec2 w0 = shore_profile(first, th_first);
	vec2 w1 = shore_profile(second, th_second);
	vec2 sway = first.g / first.k * w0.y + second.g / second.k * w1.y;
	return vec3(sway.x, w0.x + w1.x, sway.y);
}

// Shore waves at the water resting at world_xz: returns (dx, eta, dz).
vec3 shore_wave(vec2 world_xz) {
	ShoreTrain first;
	ShoreTrain second;
	if (!shore_trains(world_xz, first, second)) {
		return vec3(0.0);
	}
	return shore_offset(first, second, first.th, second.th);
}

// The waves' height at world_xz, a short way from the spot whose fade and shore trains are given: for the march to the sun.
// Of the shore waves only the phase and the height are read anew. sway: how far the water at that spot is drawn from
// where it rests, for the wakes. The film on dry sand is left out (the ground's own shadow covers it).
float wave_height_near(vec2 world_xz, vec2 sway, float fade, bool shore_here, ShoreTrain first, ShoreTrain second) {
	vec2 rel = world_xz - grid_center;
	vec2 cuv_r = clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	vec2 from_center = abs(rel / ripple_domain_size);
	float inside = 1.0 - smoothstep(0.46, 0.5, max(from_center.x, from_center.y));
	float h = mix(water_level, ripple_height_at(cuv_r), inside) + ocean_height_all(world_xz).r * fade;
#ifdef WATER_HAS_SHORE_WAVES
	if (shore_here) {
		vec4 a = texture(shore_wave_tex_a, cuv_r);
		h += shore_profile(first, a.x - shore_wave_omega.x * water_time).x * min(a.y / max(first.height, 1e-4), 2.0);
		h += shore_profile(second, a.z - shore_wave_omega.y * water_time).x * min(a.w / max(second.height, 1e-4), 2.0);
	}
#endif
	return h + wake_height(world_xz + sway);
}

vec3 surface_offset(vec2 world_xz) {
	vec2 rel = world_xz - grid_center;
	vec2 cuv_r = clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	float fade = fade_r(world_xz, cuv_r);
	// Negative: the displacement points away from crests in this FFT's sign
	// convention, so moving against it gathers points into the crests.
	vec2 d = -choppiness * fade * ocean_disp_all(world_xz).rg;
	// The ripple layer isn't periodic: past its domain, ease back to still water.
	vec2 from_center = abs(rel / ripple_domain_size);
	float inside = 1.0 - smoothstep(0.46, 0.5, max(from_center.x, from_center.y));
	float ripple = mix(water_level, ripple_height_at(cuv_r), inside);
	float h = ripple + ocean_height_all(world_xz).r * fade;
	vec3 shore = shore_wave(world_xz);
	h += shore.y;
	d += shore.xz;
	// The wake grid is laid out where the water is now, not where it rests
	// (its sources sit under the hull, and sample_height() reads it there):
	// read it at this point's displaced position.
	h += wake_height(world_xz + d);
	// Never below the ground: over dry sand (and in the deepest troughs over
	// shallows) the surface lies on the sand as a thin film, which is where
	// the swash shows.
	float ground = water_level - depth_r(world_xz, cuv_r);
	if (ground + swash_film_thickness > h) {
		// Only on ground a film can lie on: a rock's or a wall's steep side is no beach, and lifting the surface
		// onto whatever stands there drew the mesh's triangles up its faces as dark teeth from the waterline to
		// its top. There the surface stays where the water is, hidden inside the rock, cut out by the shore.
		const float e = 0.35;
		vec2 du = vec2(e) / ripple_domain_size;
		float gx = depth_r(world_xz - vec2(e, 0.0), clamp(cuv_r - vec2(du.x, 0.0), vec2(0.0), vec2(1.0))) - depth_r(world_xz + vec2(e, 0.0), clamp(cuv_r + vec2(du.x, 0.0), vec2(0.0), vec2(1.0)));
		float gz = depth_r(world_xz - vec2(0.0, e), clamp(cuv_r - vec2(0.0, du.y), vec2(0.0), vec2(1.0))) - depth_r(world_xz + vec2(0.0, e), clamp(cuv_r + vec2(0.0, du.y), vec2(0.0), vec2(1.0)));
		float steep = length(vec2(gx, gz)) / (2.0 * e);
		// And only as high as swash runs up a beach (a few metres over the still water): the depth texture is
		// clamped at the square's edge, so land along the edge carried on outward as ground hundreds of metres
		// up, and the surface lifted onto it stood in the sky as thin dark posts over the horizon.
		float runup = 1.0 - smoothstep(3.0, 6.0, ground - water_level);
		h = mix(h, max(h, ground + swash_film_thickness), runup * (1.0 - smoothstep(0.6, 1.2, steep)));
	}
	return vec3(d.x, h, d.y);
}

#ifdef WATER_SHORT_PIXEL
// shore_trains(), and the shore waves' tangents surface_normal_pixel() takes there, from the same four lookups as its own
// but written once: each place that asks for the trains is a copy of them, a seventh of a phone's program. The wave itself
// is looked up at every point: with only its phase moved, the sun's glints at the foot of a wall went out.
bool shore_trains_tangents(vec2 world_xz, out ShoreTrain r_first, out ShoreTrain r_second, out vec3 r_tx, out vec3 r_tz) {
	r_tx = vec3(0.0);
	r_tz = vec3(0.0);
	const float es = 0.08;
	for (int i = 0; i < 4; i++) {
		vec2 way = i == 0 ? vec2(0.0) : (i == 1 ? vec2(1.0, 0.0) : vec2(-0.5, i == 2 ? 0.8660254 : -0.8660254));
		ShoreTrain a;
		ShoreTrain b;
		bool here = shore_trains(world_xz + es * way, a, b);
		if (i == 0) {
			r_first = a;
			r_second = b;
			if (!here) {
				return false;
			}
			if (max(a.amp, b.amp) <= 0.0) {
				break;
			}
		} else {
			vec3 at = shore_offset(a, b, r_first.th + dot(r_first.g, es * way), r_second.th + dot(r_second.g, es * way)) / (1.5 * es);
			r_tx += at * way.x;
			r_tz += at * way.y;
		}
	}
	return true;
}
#endif

// Exact normal of the displaced surface at the point resting at world_xz:
// tangents of P(x0) = x0 + s D(x0) + h(x0) from the FFT's own derivatives. The ripple layer has no FFT, so its slope
// is a small central difference.
// der and disp: ocean_deriv_all() and ocean_disp_all() at world_xz (the
// fragment reads them once for the normal and the foam); fade and depth: fade_r() and depth_r() there; first and
// second: shore_trains() there, or on phones the tangents shore_trains_tangents() found with them.
#ifdef WATER_SHORT_PIXEL
vec3 surface_normal_pixel(vec2 world_xz, vec4 der, vec3 disp, float fade, float depth, vec3 shore_tx, vec3 shore_tz) {
#else
vec3 surface_normal_pixel(vec2 world_xz, vec4 der, vec3 disp, float fade, float depth, ShoreTrain first, ShoreTrain second) {
#endif
	vec2 rel = world_xz - grid_center;
	vec2 cuv_r = clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	float s = -choppiness * fade;
	float dxz = disp.b;
	const float e = 0.2;
#ifdef WATER_SHORT_PIXEL
#ifdef WATER_NO_SOLVER
	vec2 r_slope = vec2(0.0);
#else
	vec2 r_slope = grid_bspline_slope(ripple_height_tex, cuv_r) / ripple_domain_size;
#endif
	float rx = r_slope.x;
	float rz = r_slope.y;
#else
	vec2 du = vec2(e) / ripple_domain_size;
	float rx = (solver_grid(ripple_height_tex, cuv_r + vec2(du.x, 0.0)).r - solver_grid(ripple_height_tex, cuv_r - vec2(du.x, 0.0)).r) / (2.0 * e);
	float rz = (solver_grid(ripple_height_tex, cuv_r + vec2(0.0, du.y)).r - solver_grid(ripple_height_tex, cuv_r - vec2(0.0, du.y)).r) / (2.0 * e);
#endif
	// The ripple layer steps at the waterline (dry cells report their wet
	// neighbours' mean), which the sun picked out as bright streaks along the
	// shore; over the sand the swash film just follows the ground.
	float wet_w = smoothstep(0.0, 0.15, depth);
	rx *= wet_w;
	rz *= wet_w;
	// Wake slopes (zero over the shore grid), at the displaced position as
	// surface_offset() reads the wake.
	const float ew = 0.12;
	vec2 wake_xz = world_xz + s * disp.rg;
	rx += (wake_height(wake_xz + vec2(ew, 0.0)) - wake_height(wake_xz - vec2(ew, 0.0))) / (2.0 * ew);
	rz += (wake_height(wake_xz + vec2(0.0, ew)) - wake_height(wake_xz - vec2(0.0, ew))) / (2.0 * ew);
	vec3 tx = vec3(1.0 + s * der.z, der.x * fade + rx, s * dxz);
	vec3 tz = vec3(s * dxz, der.y * fade + rz, 1.0 + s * der.w);
#ifdef WATER_SHORT_PIXEL
	tx += shore_tx;
	tz += shore_tz;
#elif defined(WATER_HAS_SHORE_WAVES)
	// The shore waves move points sideways as well as up (and fold the surface over in a plunging lip): their tangents by
	// differences between three points 8 cm round this one (the fewest whose error falls with the square of the distance).
	// The phase comes from its gradient, not from three lookups: a filter's 8 bits of position are too coarse for it.
	if (max(first.amp, second.amp) > 0.0) {
		const float es = 0.08;
		for (int i = 0; i < 3; i++) {
			vec2 way = i == 0 ? vec2(1.0, 0.0) : vec2(-0.5, i == 1 ? 0.8660254 : -0.8660254);
			ShoreTrain a;
			ShoreTrain b;
			shore_trains(world_xz + es * way, a, b);
			vec3 at = shore_offset(a, b, first.th + dot(first.g, es * way), second.th + dot(second.g, es * way)) / (1.5 * es);
			tx += at * way.x;
			tz += at * way.y;
		}
	}
#endif
	return normalize(cross(tz, tx));
}

float foam_hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float foam_value_noise(vec2 p) {
	return wf_noise(p);
}

float foam_fbm(vec2 p) {
	return 0.5 * foam_value_noise(p) + 0.3 * foam_value_noise(p * 2.3 + 7.1) + 0.2 * foam_value_noise(p * 5.1 - 3.3);
}

// How much of the surface foam covers, from its amount (docs/ideas/water.md "Ocean detail"). Fresh foam is a
// solid sheet. As it drains, films rupture: holes open, each its own size (some cells hold, some open wide),
// and grow until only torn strands of the borders between them are left (Plateau borders: Weaire and Hutzler
// 1999), drawn out a little along the wind's surface drift: the marbled lace an old whitecap leaves. Holes at
// three scales (about 2, 0.7 and 0.2 m) with ragged edges; clumps of bubbles (centimetres to a decimetre) give
// the sheet its grain. Each layer fades to its mean cover where it is finer than the pixel (footprint, m).
float foam_structure(vec2 p, float amount, float footprint) {
	// Drawn out about one and a half times along the drift (water_foam_shared.h).
	return wf_structure(p, amount, footprint, foam_streak_dir, 0.5, foam_detail_scale, foam_crisp);
}

// The bubbles' own normal (each a low dome a few cm across), for the light to catch the foam's grain; up past a
// centimetre a pixel.
vec3 foam_bubble_normal(vec2 p, float footprint) {
	float grain = 1.0 - clamp((footprint - 0.015) / 0.04, 0.0, 1.0);
	if (grain <= 0.0) {
		return vec3(0.0, 1.0, 0.0);
	}
	// The slope of the clumps' smooth height (the same noise as foam_structure's clumps, unwarped).
	const float e = 0.01;
	float h0 = foam_fbm(p * 16.0 + 4.7);
	float hx = foam_fbm((p + vec2(e, 0.0)) * 16.0 + 4.7);
	float hz = foam_fbm((p + vec2(0.0, e)) * 16.0 + 4.7);
	vec2 g = vec2(hx - h0, hz - h0) / e * 0.03 * grain;
	return normalize(vec3(-g.x, 1.0, -g.y));
}

// Visible foam for the water resting at world_xz: the persistent foam amount, drawn as foam
// (foam_structure: solid when fresh, draining into a lace of borders as it fades).
// fade: fade_r() there; shore_white: shore_trains_white() there.
float foam_at_with(vec2 world_xz, vec4 der, vec3 disp, float fade, float shore_white) {
	vec2 rel = world_xz - grid_center;
	// The distance from the camera, for the foam's pixel footprint: the open sea's mesh sits under the camera
	// (mesh_offset from the grid's centre); a following square is centred on it. A world's sea is centred on the
	// world, so its distance from the grid's centre drew full-detail chips a kilometre out (single bright pixels
	// along the horizon) and blurred the foam by a world-centre far from the camera.
	float view_dist = length(mesh_open ? rel - mesh_offset : rel);
	// The foam amount is a bilinear texture: up close its contours (a patch's crisp edge) run as straight
	// segments across each texel, with wedge corners where they meet. Its lookup is wandered by smooth noise
	// about a texel long (a few decimetres), which bends those segments without moving the foam more than that.
	vec2 wander = vec2(foam_value_noise(world_xz * 1.3 + 3.1), foam_value_noise(world_xz * 1.3 - 5.3)) - 0.5;
	float amount = ocean_foam_all(world_xz + 0.5 * wander) * fade;
	// Each cascade's foam pass sees only its own waves, but crests break
	// where they add up: the long swell steepens the chop riding on it. The
	// Jacobian of the summed displacement (Tessendorf) catches those crests
	// as they break; the persistent foam stays per cascade.
	if (wave_cascade_count > 1 && foam_crest_threshold > -50.0) {
		float s = -choppiness;
		float dxz = disp.b;
		float jacobian = (1.0 + s * der.z) * (1.0 + s * der.w) - s * s * dxz * dxz;
		amount = max(amount, clamp((foam_crest_threshold - jacobian) / 0.25, 0.0, 1.0) * fade);
	}
	// Streaks: older foam drawn out downwind (Langmuir windrows keep it in lines; Thorpe 2004), read back
	// along the wind from the persistent foam.
	// Each lane a third of a metre wide across the wind trails its own distance (fixed to the water), so the
	// trails break into lines rather than repeating the patch whole.
	if (foam_streaks > 0.0) {
		vec2 sd = foam_streak_dir;
		float lane = floor(dot(world_xz, vec2(-sd.y, sd.x)) * 3.0);
		float d1 = 1.5 + 5.0 * foam_hash(vec2(lane, 3.7));
		float d2 = 4.0 + 8.0 * foam_hash(vec2(lane, 9.1));
		// The finest cascade's foam only: the long ones' cells are metres wide and trail as blurred smears.
		float trail = min(max(ocean_tex(ocean_foam_tex, world_xz - sd * d1).r * (1.0 - d1 / 14.0), ocean_tex(ocean_foam_tex, world_xz - sd * d2).r * (1.0 - d2 / 14.0)), 1.0);
		amount = max(amount, 0.8 * trail * fade * foam_streaks);
		// The windrows themselves (Beaufort 8 and up: "foam blown in well-marked streaks along the wind"): narrow
		// lines along the wind a few metres apart, wandering a little and broken into lengths of tens of metres.
		// They are what reads as a gale from a low view, converging on the horizon downwind.
		float along = dot(world_xz, sd);
		float across = dot(world_xz, vec2(-sd.y, sd.x)) + 1.5 * foam_value_noise(vec2(along * 0.02, 3.1)) + 0.4 * foam_value_noise(vec2(along * 0.1, 8.3));
		// Value noise stretched about thirty to one along the wind in three octaves, cut at a high level: many
		// thin marbled filaments rather than painted lines.
		vec2 sq = vec2(along * 0.08, across * 4.0);
		float v = 0.55 * foam_value_noise(sq) + 0.3 * foam_value_noise(sq * vec2(3.0, 2.1) + 5.0) + 0.15 * foam_value_noise(sq * vec2(9.0, 1.3) + 11.0);
		// Broken along their length every few metres, and only gently denser in places (no bands that end).
		float broken = smoothstep(0.3, 0.6, foam_value_noise(vec2(along * 0.25, across * 2.0) + 3.0));
		float streak = smoothstep(0.55, 0.78, v) * broken * (0.6 + 0.4 * foam_value_noise(vec2(along * 0.01, across * 0.03)));
		// A pixel's rough footprint (about 2 mrad, from the grid's centre, which follows the camera; no
		// derivatives, as the vertex stage calls this too): past where the filaments are thinner than a pixel
		// they fade toward their mean cover rather than shimmering.
		streak = mix(streak, 0.06, clamp(0.002 * view_dist * 4.0 - 0.2, 0.0, 1.0));
		amount = max(amount, 0.6 * streak * fade * foam_streaks);
	}
	// White water from the live flow (its velocity texture's b), fading out at the square's edge.
#ifdef WATER_HAS_FLOW
	if (WF_FLOW_FOAM_LIVE) {
		vec2 cuv_r = clamp(rel / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
		vec2 a = abs(rel / ripple_domain_size);
		amount = max(amount, texture(flow_tex, cuv_r).b * (1.0 - smoothstep(0.44, 0.5, max(a.x, a.y))));
	}
#endif
	amount = max(amount, shore_white);
	// Wake foam at the displaced position, as surface_offset() reads the wake.
	amount = max(amount, wake_foam(world_xz - choppiness * fade * disp.rg));
	if (amount < 1e-3) {
		return 0.0;
	}
	// Thickness follows the surface's squeeze (War Thunder, NVIDIA 2015): foam bunched on a compressed crest
	// is thicker, foam on stretched water thinner.
	{
		float s = -choppiness * fade;
		float jac = (1.0 + s * der.z) * (1.0 + s * der.w) - s * s * disp.b * disp.b;
		amount *= mix(1.2, 0.85, smoothstep(0.4, 1.4, jac));
	}
	// The structure is carried with the foam (the same two phases as the current).
	vec4 o;
	float w = flow_phases(world_xz, o);
	float footprint = 0.002 * view_dist + 0.002;
	// Through one call: compilers inline each, and the structure is most of this shader's code.
	float f = 0.0;
	for (int k = 0; k < 2; k++) {
		float f_k = foam_structure(world_xz - (k == 0 ? o.xy : o.zw), amount, footprint);
		if (w >= 1.0) {
			f = f_k;
			break;
		}
		f += f_k * (k == 0 ? w : 1.0 - w);
	}
	return f;
}

// The bubble plume's share under the water resting at world_xz, seen along view direction d through normal n:
// the persistent foam read where the refracted view reaches the plume (two depths, so it reads soft and deep).
float bubbles_under(vec2 world_xz, vec3 d, vec3 n) {
	vec3 t = refract(d, n, 1.0 / 1.333);
	if (dot(t, t) < 1e-6) {
		return 0.0;
	}
	vec2 step_xz = t.xz / max(-t.y, 0.25);
	// Three depths through the plume. The plume is dense only under fresh breaking (its large bubbles rise out
	// within a few seconds, while the thin surface lace lingers), so only strong foam above reads as a plume.
	float b = 0.0;
	const vec3 depth = vec3(0.4, 1.0, 1.8);
	WF_KEEP for (int k = 0; k < 3; k++) {
		b += ocean_foam_all(world_xz + step_xz * bubble_depth * depth[k]);
	}
	// At grazing views the surface mirrors the sky and the plume's light hardly gets out.
	return smoothstep(0.12, 0.6, b / 3.0) * smoothstep(0.15, 0.4, -d.y);
}

// Value noise's gradient (Quilez), for the roller's churn.
vec2 foam_noise_grad(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 du = 6.0 * f * (1.0 - f);
	vec2 u = f * f * (3.0 - 2.0 * f);
	vec4 c = wf_corners(i);
	return du * (vec2(c.y - c.x, c.z - c.x) + (c.x - c.y - c.z + c.w) * u.yx);
}

// The height of a breaking crest above its local mean, for its roller. A whitecap on the chop rides wherever
// the long swell puts it: measured from mean sea level, the chop breaking in a swell trough (a few hundred
// metres of the sea at once, in a gale) would get no roller. The chop's crest (the two shortest cascades,
// up to a couple of hundred metres) and the swell's are counted each from its own mean.
float roller_crest(vec2 world_xz) {
	vec4 o;
	float w = flow_phases(world_xz, o);
	float h_short = wave_tex(ocean_height_tex, ocean_domain_size, world_xz, tile_blend, o, w).r + wave_tex(cascade_height_1, cascade_domain_1, world_xz, cascade_blends(cascade_domain_1), o, w).r;
	float h_long = 0.0;
	if (wave_cascade_count > 2) {
		h_long += wave_tex(cascade_height_2, cascade_domain_2, world_xz, cascade_blends(cascade_domain_2), o, w).r;
	}
	if (wave_cascade_count > 3) {
		h_long += wave_tex(cascade_height_3, cascade_domain_3, world_xz, cascade_blends(cascade_domain_3), o, w).r;
	}
	return max(h_short, 0.0) + max(h_long, 0.0);
}

// Where the roller rides and how high its crest stands, blurred over a couple of metres: five taps 1.2 m
// apart, centred a little behind (upwind of) the point. The fold and the fresh foam are sharp at a point;
// followed pointwise on a mesh 60 cm apart they raised one or two vertices into a cone (a snow-capped peak).
// Broad, the band rises over several vertices, rounded, and is lower at its front where it spills down
// the face. Fresh dense persistent foam marks it: it starts with the fold and lasts while the wave keeps
// breaking (Duncan 1981), fading as the foam drains.
float roller_band(vec2 world_xz, out float r_crest) {
	vec2 c = world_xz - roller_dir * 0.4;
	float m = 0.0;
	float cr = 0.0;
	for (int i = 0; i < 5; i++) {
		vec2 o = i == 0 ? vec2(0.0) : vec2(i == 1 ? 1.2 : (i == 2 ? -1.2 : 0.0), i == 3 ? 1.2 : (i == 4 ? -1.2 : 0.0));
		m += ocean_foam_all(c + o);
		cr += roller_crest(c + o);
	}
	r_crest = cr / 5.0;
	return smoothstep(0.3, 0.75, m / 5.0);
}

// The roller on a breaking crest at world_xz: a rounded band of churned white water riding the crest's
// front where it breaks, on average about half the crest's height above its mean (a fifth of the wave's
// height; Duncan 1981: 0.1 to 0.3), eased toward 40 cm, lumpy and boiling, leaning forward along the waves'
// travel.
// r_grad: the slope of the roller's churn (the band and the crest vary slowly).
float roller_height_grad(vec2 world_xz, out vec2 r_grad, out float r_fold) {
	r_grad = vec2(0.0);
	r_fold = 0.0;
	if (roller_strength <= 0.0 || wave_cascade_count < 2 || foam_crest_threshold < -50.0) {
		return 0.0;
	}
	float crest;
	float b = roller_band(world_xz, crest);
	r_fold = b;
	if (b <= 0.0 || crest <= 0.0) {
		return 0.0;
	}
	// Churned into lobes a couple of metres across (rounded at the mesh's spacing), boiling and drifting with
	// the crest; the finer octaves (bubbly, down to a few cm) only in the slope.
	vec2 q = world_xz * 0.55 - roller_dir * water_time * 0.6;
	vec2 q1 = q + vec2(0.0, water_time * 0.35);
	vec2 q2 = q * 2.1 - vec2(water_time * 0.5, 3.0);
	vec2 q3 = q * 14.0 + vec2(water_time * 2.3, -water_time * 1.7);
	vec2 q4 = q * 35.0 - vec2(water_time * 3.1, 5.0);
	float churn = 0.7 * foam_value_noise(q1) + 0.3 * foam_value_noise(q2);
	float k = roller_strength * 0.5 * crest * sqrt(b);
	// Eased toward 40 cm: on a gale's metres-high crests the full share would stand far above the band's width.
	float cap = 0.4 * roller_strength;
	float raw = k * (0.5 + 0.8 * churn);
	float e = tanh(raw / cap);
	r_grad = (1.0 - e * e) * k * 0.8 * (0.7 * 0.55 * foam_noise_grad(q1) + 0.3 * 0.55 * 2.1 * foam_noise_grad(q2))
			+ b * roller_strength * (0.006 * 0.55 * 14.0 * foam_noise_grad(q3) + 0.0025 * 0.55 * 35.0 * foam_noise_grad(q4));
	return cap * e;
}

float foam_at(vec2 world_xz) {
	vec2 cuv_r = clamp((world_xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	ShoreTrain first;
	ShoreTrain second;
	shore_trains(world_xz, first, second);
	return foam_at_with(world_xz, ocean_deriv_all(world_xz), ocean_disp_all(world_xz).rgb, fade_r(world_xz, cuv_r), shore_trains_white(first, second, world_xz, vec2(0.0)));
}

// Visible shore foam at world_xz: finer, heavier lace at partial strength.
)"
									R"(
// Ripple-grid UV for the shore's moving patterns (swash, wet sand, shore
// foam), mirror-repeated past the simulated square: they carry on down the
// beach without a seam instead of stretching the edge row into straight
// lines. (The still-water depth itself stays clamped, so land and sea are
// never mirrored into each other.)
vec2 shore_pattern_uv(vec2 world_xz) {
	vec2 u = (world_xz - grid_center) / ripple_domain_size + 0.5;
	return 1.0 - abs(mod(u, 2.0) - 1.0);
}

// footprint: the pixel's size on the water (m). The field is a coarse grid (cells of 25 cm and more): drawn as
// smooth blobs it read up close as a blurred white veil over the swash, so it is drawn as foam (foam_structure: a
// sheet where fresh, draining into lace and holes), as the open sea's and the rocks' are.
float shore_foam_at(vec2 world_xz, float footprint) {
	vec2 q = world_xz * foam_detail_scale * 2.2 + 31.0;
	float ns = 0.5 * foam_value_noise(q) + 0.5 * foam_value_noise(q * 2.3 - 11.0);
	float shore = solver_grid(shore_foam_tex, shore_pattern_uv(world_xz)).r * (1.0 - beyond_w(world_xz));
	float g = clamp(shore * (1.0 + shore_foam_breakup) - ns * shore_foam_breakup, 0.0, 1.0);
	g = g * g * (3.0 - 2.0 * g);
	if (g <= 0.0) {
		return 0.0;
	}
	// The field's amount is how much foam the swash has left, not how fresh it is: a backwash's foam is old, drained
	// foam, so it is drawn at about half (open lace with clear film between) and only the thickest stays a sheet.
	return foam_structure(world_xz + vec2(water_time * 0.05, -water_time * 0.03), 0.5 * g * g + 0.1 * g, footprint) * shore_foam_strength;
}

// White water where the sea meets a steep face: churned foam against each stack, boulder and cliff foot that widens
// as a crest arrives (the wash) and draws back in the trough, thickest on the side the waves strike and drawn out in
// the lee, draining outward into the lace and holes of the open sea's foam (foam_structure: fresh foam is a sheet,
// older foam a web of borders), plus a wash over rock tops just under the surface as the crests cross them.
// footprint: the pixel's size on the water (m), so the lace fades to its mean cover where finer than a pixel.
float body_foam_at(vec2 world_xz, float footprint) {
	if (body_foam_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 uv = (world_xz - body_foam_rect.xy) / body_foam_rect.z;
	float edge = min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y));
	if (edge <= 0.0) {
		return 0.0;
	}
	float amount = min(solver_tex(body_foam_tex, uv).b, 1.0) * smoothstep(0.0, 0.1, edge);
	if (amount < 0.01) {
		return 0.0;
	}
	// The sea's own foam structure at its amount: churned where fresh, opening into lace as it drains.
	return foam_structure(world_xz, amount, footprint);
}

float contact_foam_at(vec2 world_xz, float footprint) {
	if (!WF_CONTACT_FOAM_ON) {
		return 0.0;
	}
#ifdef WATER_HAS_CONTACT_FOAM
	vec2 uv = (world_xz - contact_center) / contact_extent + 0.5;
	vec2 edge = min(uv, 1.0 - uv);
	float inside = smoothstep(0.0, 0.05, min(edge.x, edge.y));
	if (inside <= 0.0) {
		return 0.0;
	}
	vec3 c = texture(contact_foam_tex, uv).rgb;
	if (c.g < 0.004 && c.b < 0.004) {
		return 0.0;
	}
	float d = c.r * 16.0; // (WaterContactMap::RANGE)
	// Away from the rock: the distance's gradient (a texel either way). Waves travel with the wind: the water on the
	// rock's upwind side takes their impact, the lee their spent foam.
	vec2 texel = vec2(1.0) / vec2(textureSize(contact_foam_tex, 0));
	vec2 gd = vec2(texture(contact_foam_tex, uv + vec2(texel.x, 0.0)).r - texture(contact_foam_tex, uv - vec2(texel.x, 0.0)).r,
			texture(contact_foam_tex, uv + vec2(0.0, texel.y)).r - texture(contact_foam_tex, uv - vec2(0.0, texel.y)).r);
	vec2 away = dot(gd, gd) > 1e-10 ? normalize(gd) : vec2(0.0);
	vec2 wave_dir = dot(foam_streak_dir, foam_streak_dir) > 1e-6 ? normalize(foam_streak_dir) : vec2(1.0, 0.0);
	float facing = -dot(away, wave_dir); // 1 on the face the waves strike, -1 in the lee
	// The water's height here against the sea's: up at a crest, down in a trough.
	float pump = smoothstep(-0.6, 1.0, ocean_height_all(world_xz).r / max(contact_wave_height * 0.5, 0.05));
	float w = contact_foam_width * mix(0.45, 1.6, pump) * mix(1.0, 1.7, max(facing, 0.0));
	// Fresh against the rock, draining with distance (further in the lee, where the backwash carries it).
	float reach = w * mix(1.0, 1.8, max(-facing, 0.0));
	float fall = 1.0 - smoothstep(0.0, 2.2 * reach, d);
	float amount = c.g * 0.75 * fall * fall * mix(0.7, 1.0, max(facing, 0.0));
	// On the rock's own top (its cells stand above the still water, so the distance is nil there): only a crest
	// washing over it draws water there, poured off as torn lace rather than the full sheet of the waterline (a
	// sheet laid on the top read as a white slab pasted on the rock, not wrapping round it).
	float top = 1.0 - smoothstep(0.0, 1.5 * contact_extent * texel.x, d);
	amount *= mix(1.0, 0.2 + 0.6 * smoothstep(0.5, 1.0, pump), top);
	// Over a shoulder of rock just under the surface the water stays churned (aerated), most as a crest crosses it:
	// thin, torn lace between crests (a solid sheet there read as a white slab laid on the rock), closing up only
	// as a crest pours over.
	amount = max(amount, c.b * mix(0.12, 0.6, smoothstep(0.3, 0.95, pump)));
	if (amount < 0.01) {
		return 0.0;
	}
	// The open sea's own foam structure, drifting slowly as the backwash stirs it, read at its amount: a sheet at
	// the rock, opening into holes and torn strands further out, its edge ragged rather than a smooth outline.
	vec2 drift = vec2(water_time * 0.07, -water_time * 0.05);
	float cover = foam_structure(world_xz + drift, clamp(amount, 0.0, 1.0), footprint);
	return cover * contact_foam_strength * inside;
#else
	return 0.0;
#endif
}

// Water depth (m) above the moving waterline: the still-water depth minus an
// offset in [0, swash_reach] -- small under an arriving crest (the edge
// reaches in), large between crests, jittered by slow noise. <= 0 is past
// the visible edge. depth: depth_r() there; swash: the swash film's height there (swash_tex's red);
// shore_eta: the shore waves' height there.
float shore_signal(vec2 world_xz, float time, float depth, float swash, float shore_eta) {
	float eta = ocean_height_all(world_xz).r + shore_eta; // unfaded: the waves arriving here
	// Lobes a few meters across (like real swash), drifting, with the waves
	// pushing the whole edge in and out over time.
	vec2 p = world_xz * 0.45;
	float n = 0.65 * foam_value_noise(p + vec2(time * 0.12, time * 0.05)) + 0.35 * foam_value_noise(p * 2.4 - vec2(time * 0.07, 0.0));
	float wave = clamp(eta / max(swash_wave_height, 1e-3), -1.0, 1.0);
	// Still water (no waves to run up: shore_wave_activity 0) has no swash, so its edge is the still-water line.
	// Pulled back by the swash's reach, a pool shallower than it lost its whole surface (cut out by alpha; under
	// path tracing only the outline stayed, a strip that let rays into the water with no way out).
	float offset = swash_reach * shore_wave_activity * clamp(0.5 + (n - 0.5) * 1.6 - 0.35 * wave, 0.0, 1.0);
	vec2 q = world_xz * shore_detail_scale;
	float eb = 0.5 * foam_value_noise(q * 2.3 + vec2(time * 0.25, 0.0)) + 0.3 * foam_value_noise(q * 6.1 + vec2(3.0, time * 0.4)) + 0.2 * foam_value_noise(q * 15.0 - 7.0);
	float run_up = swash * (1.0 - beyond_w(world_xz));
	float jitter = (eb - 0.5) * 2.0 * swash_edge_breakup * shore_wave_activity;
	// On dry sand the jitter may only pull the edge back, never add water
	// past what the swash covers -- or it left a permanent fringe of rim
	// foam just above the still-water line.
	jitter = depth > 0.0 ? jitter : min(jitter, run_up);
	// The pull-back gives way where a swash is running up, so over the sand
	// the film reaches exactly as far as the run-up (and the wet sand); with
	// no swash it applies right up to the still-water line, or a sliver of
	// water was left showing along it.
	return depth - offset * (1.0 - smoothstep(0.0, 0.08, run_up)) + run_up + jitter;
}

// The camera under water.

// Height of the displaced surface above world_xz (choppy offset inverted, as the RT vertex() does).
float surface_height_world(vec2 world_xz, float base_y) {
	vec2 p = world_xz;
	for (int i = 0; i < 3; i++) {
		p = world_xz - surface_offset(p).xz;
	}
	return base_y + surface_offset(p).y;
}

vec3 uw_sigma_t() {
	return max((pathtraced_absorption + sediment_absorption), vec3(0.0)) + max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0));
}

float uw_hg(float cos_theta, float g) {
	float g2 = g * g;
	return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * cos_theta, 1e-4), 1.5));
}

// The integral of exp(-b t) over [0, L], per channel.
vec3 uw_segment(vec3 b, float len) {
	vec3 r;
	for (int i = 0; i < 3; i++) {
		r[i] = abs(b[i] * len) < 1e-4 ? len : (1.0 - exp(-b[i] * len)) / b[i];
	}
	return r;
}

// Single scattering toward the eye over len metres of water along d (unit), from a point z0 metres
// under the surface, in closed form: at depth z the sun is dimmed by exp(-sigma_t z / mu) along its
// refracted slant and the sky by exp(-1.2 sigma_t z) (diffuse light crossing the Snell window
// slantwise); the sun scatters by the water's Henyey-Greenstein phase, the sky isotropically
// (half the sphere lit). The path tracer does the same by sampling.
vec3 uw_inscatter(float z0, vec3 d, float len) {
	vec3 st = uw_sigma_t();
	vec3 ss = max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0));
	float mu = max(-underwater_sun_direction.y, 0.05);
	vec3 a = st / mu;
	vec3 sun = underwater_sun_irradiance * uw_hg(dot(underwater_sun_direction, -d), water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy)) *
			exp(-a * z0) * uw_segment(st - a * d.y, len);
	vec3 k = st * 1.2;
	vec3 sky = underwater_sky_radiance * 0.5 * exp(-k * z0) * uw_segment(st - k * d.y, len);
	return ss * (sun + sky);
}

#if (defined(UNDERWATER_FOG) || defined(UNDERWATER_SURFACE)) && !defined(RT)
// The waves' focusing of the sun at a point in the water (docs/ideas/water.md, "Light shafts through the waves"): the
// light-space caustics map holds the irradiance ratio R at caustics_ref_depth along each refracted sun ray (the area
// of a ray bundle at the surface over its area there: Wallace 2011, Unity HDRP's water). Under a surface lens the
// bundle's area changes linearly with the distance along the ray to first order, so at a slant distance s the ratio
// is 1 / |1 + (s / s_ref) (1 / R - 1)|: even light just under the surface, sharpening toward the reference depth, the
// same ray's light all along it, so the pattern draws out into shafts along the sun. Capped as the map is (64 at a
// focus), faded where the bed lookup fades (the map's edge, far below the reference depth where the sun's disc blurs
// it) and over the grid's last eighth.
float uw_caustic_at(vec3 q, float z) {
#ifdef WATER_NO_SOLVER
	return 1.0;
#else
	if (!caustics_on || !underwater_caustic_shafts) {
		return 1.0;
	}
	vec3 r = underwater_sun_direction;
	float mu = max(-r.y, 0.05);
	float s = z / mu;
	vec3 l = q + r * (caustics_ref_depth - s) - caustics_origin;
	vec2 cuv = vec2(dot(l, caustics_right), dot(l, caustics_up)) / caustics_half_extent * 0.5 + 0.5;
	if (any(lessThanEqual(cuv, vec2(0.0))) || any(greaterThanEqual(cuv, vec2(1.0)))) {
		return 1.0;
	}
	vec2 c = textureLod(caustics_tex, cuv, 0.0).rg;
	float e_ref = max(c.r + (1.0 - clamp(c.g, 0.0, 1.0)), 1.0 / 64.0);
	float e = min(1.0 / max(abs(1.0 + (s / max(caustics_ref_depth, 0.01)) * (1.0 / e_ref - 1.0)), 1.0 / 64.0), 64.0);
	vec2 edge = min(cuv, 1.0 - cuv);
	float zr = caustics_ref_depth * mu;
	float fade = smoothstep(0.0, 0.08, min(edge.x, edge.y)) * (1.0 - smoothstep(3.0 * zr, 8.0 * zr, z));
	vec2 x_in = abs(q.xz - r.xz * s - caustics_origin.xz);
	fade *= 1.0 - smoothstep(0.875 * caustics_grid_half, caustics_grid_half, max(x_in.x, x_in.y));
	return mix(1.0, e, fade);
#endif
}

// uw_inscatter with the sun's shadows (docs/ideas/water.md, "Shadows in the water"): the sun's share marched
// in steps from p0 along d, each step lit as far as the light reached the point where it entered the water
// (sun_visibility there: the shadow maps and the cloud projector, as the surface itself takes them), and
// integrated in closed form within the step. The march covers the near water, where shafts show; past it the
// last step's light carries on. jitter (0..1) moves the samples within their steps from pixel to pixel.
vec3 uw_inscatter_shadowed(vec3 p0, float z0, vec3 d, float len, float jitter) {
	vec3 st = uw_sigma_t();
	vec3 ss = max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0));
	vec3 sd = underwater_sun_direction;
	float mu = max(-sd.y, 0.05);
	vec3 a = st / mu;
	vec3 k = st - a * d.y;
	const int STEPS = 24;
	float reach = min(len, 5.0 / max(dot(st, vec3(1.0 / 3.0)), 1e-3));
	float dt = reach / float(STEPS);
	vec3 sun = vec3(0.0);
	vec3 vis = vec3(1.0);
	for (int i = 0; i < STEPS; i++) {
		float t = float(i) * dt;
		vec3 q = p0 + d * (t + jitter * dt);
		// Back up the refracted sun ray to the surface over the point.
		float z = max(z0 - d.y * (t + jitter * dt), 0.0);
		vis = sun_visibility(q - sd * (z / mu));
		sun += vis * uw_caustic_at(q, z) * exp(-k * t) * uw_segment(k, dt);
	}
	if (len > reach) {
		sun += vis * exp(-k * reach) * uw_segment(k, len - reach);
	}
	sun *= underwater_sun_irradiance * uw_hg(dot(sd, -d), water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy)) * exp(-a * z0);
	vec3 kk = st * 1.2;
	vec3 sky = underwater_sky_radiance * 0.5 * exp(-kk * z0) * uw_segment(st - kk * d.y, len);
	return ss * (sun + sky);
}

// Lamp beams (docs/ideas/water.md "Lamp beams under water"): each lamp's single scattering along the view ray
// from p0 along d for len, marched in 12 jittered steps over the stretch inside the lamp's range: the light's
// irradiance by Godot's own falloff and cone, the phase, and the water's extinction on both legs.
vec3 uw_lamps(vec3 p0, vec3 d, float len, float jitter) {
	vec3 total = vec3(0.0);
	vec3 st = uw_sigma_t();
	vec3 ss = max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0));
	for (int i = 0; i < min(uw_lamp_count, 4); i++) {
		vec3 c = uw_lamp_pos[i].xyz;
		float range = uw_lamp_pos[i].w;
		vec3 oc = p0 - c;
		float b = dot(oc, d);
		float disc = b * b - (dot(oc, oc) - range * range);
		if (disc <= 0.0) {
			continue;
		}
		float sq = sqrt(disc);
		float t0 = max(-b - sq, 0.0);
		float t1 = min(-b + sq, len);
		if (t1 <= t0) {
			continue;
		}
		const int STEPS = 12;
		float dt = (t1 - t0) / float(STEPS);
		vec3 sum = vec3(0.0);
		for (int k = 0; k < STEPS; k++) {
			float t = t0 + (float(k) + jitter) * dt;
			vec3 l = p0 + d * t - c;
			float r = max(length(l), 1e-3);
			l /= r;
			float nd = r / range;
			nd *= nd;
			nd *= nd;
			nd = max(1.0 - nd, 0.0);
			float att = nd * nd * pow(r, -uw_lamp_color[i].w);
			float cutoff = uw_lamp_dir[i].w;
			if (cutoff > -1.5) {
				float scos = dot(l, uw_lamp_dir[i].xyz);
				if (scos <= cutoff) {
					continue;
				}
				float rim = max(1e-4, (1.0 - scos) / max(1.0 - cutoff, 1e-4));
				att *= 1.0 - pow(rim, uw_lamp_rim[i]);
			}
			sum += att * uw_hg(dot(l, -d), water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy)) * exp(-st * (r + t)) * dt;
		}
		total += uw_lamp_color[i].rgb * sum;
	}
	return ss * total;
}

// Interleaved gradient noise (Jimenez 2014), a new pattern each frame.
float uw_jitter(vec2 frag, float time) {
	frag += 5.588238 * floor(time * 60.0);
	return fract(52.9829189 * fract(dot(frag, vec2(0.06711056, 0.00583715))));
}
#endif

// The share of the surface's light left at depth z (raster lights ignore the water above a surface).
vec3 uw_light_at_depth(float z) {
	vec3 st = uw_sigma_t();
	float mu = max(-underwater_sun_direction.y, 0.05);
	float w_sun = dot(underwater_sun_irradiance, vec3(1.0 / 3.0)) * mu / PI;
	float w_sky = dot(underwater_sky_radiance, vec3(1.0 / 3.0));
	if (w_sun + w_sky <= 0.0) {
		return exp(-st * z); // no light known yet (the first frames)
	}
	return (w_sun * exp(-st * z / mu) + w_sky * exp(-st * 1.2 * z)) / (w_sun + w_sky);
}

// Fresnel reflectance of the water's underside (exact, unpolarised), 1 past the critical angle.
float uw_fresnel_from_below(float cos_i) {
	const float n1 = 1.333;
	float sin_t2 = n1 * n1 * max(1.0 - cos_i * cos_i, 0.0);
	if (sin_t2 >= 1.0) {
		return 1.0;
	}
	float cos_t = sqrt(1.0 - sin_t2);
	float rs = (n1 * cos_i - cos_t) / (n1 * cos_i + cos_t);
	float rp = (cos_i - n1 * cos_t) / (cos_i + n1 * cos_t);
	return 0.5 * (rs * rs + rp * rp);
}

#if defined(UNDERWATER_FOG)
// A full screen pass (Crest's underwater effect, with the path tracer's medium). Its mesh is a 2 mm quad
// at the node, so the path tracer, which never shows it anyway, has nothing in the way.
void vertex() {
	POSITION = vec4(VERTEX.xy * 1000.0, 1.0, 1.0);
}

void fragment() {
#if defined(RT)
	ALPHA = 0.0;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
#else
	vec2 ndc = SCREEN_UV * 2.0 - 1.0;
	vec4 near_v = INV_PROJECTION_MATRIX * vec4(ndc, 1.0, 1.0);
	near_v /= near_v.w;
	vec3 p_near = (INV_VIEW_MATRIX * vec4(near_v.xyz, 1.0)).xyz;
	bool orthogonal = PROJECTION_MATRIX[3][3] != 0.0;
	vec3 d = orthogonal ? -INV_VIEW_MATRIX[2].xyz : (INV_VIEW_MATRIX * vec4(normalize(near_v.xyz), 0.0)).xyz;
	d = normalize(d);
	float base_y = MODEL_MATRIX[3].y;
	// Each pixel's point on the near plane against the surface over it: the water line across the lens.
	float above = p_near.y - surface_height_world(p_near.xz, base_y);
	// Meniscus: a dark line a couple of pixels wide where the surface meets the lens.
	float band = max(length(dFdy(p_near)), 1e-5) * 2.0;
	float meniscus = underwater_meniscus * exp(-(above * above) / (band * band));
	if (above > 0.0 && (d.y >= 0.0 || above > band * 8.0)) {
		if (meniscus < 0.004) {
			discard;
		}
		ALBEDO = vec3(0.0);
		ALPHA = meniscus;
	} else if (above > 0.0) {
		// Just over the water line, looking down: the mesh (straight triangles) and these heights
		// (filtered) can disagree by a few millimetres, leaving the floor seen past the near plane with
		// no surface in front of it. Fog the part of the ray under the water.
		float depth = texture(underwater_depth, SCREEN_UV).r;
		float len = 1e4;
		if (depth > 0.0) {
			vec4 o_v = INV_PROJECTION_MATRIX * vec4(ndc, depth, 1.0);
			len = distance((INV_VIEW_MATRIX * vec4(o_v.xyz / o_v.w, 1.0)).xyz, p_near);
		}
		float seg = max(len - above / -d.y, 0.0);
		vec3 scene = texture(underwater_screen, SCREEN_UV).rgb;
		ALBEDO = (scene * exp(-uw_sigma_t() * seg) + uw_inscatter(0.0, d, seg)) * (1.0 - meniscus);
		ALPHA = 1.0;
	} else {
		float z0 = -above;
		float depth = texture(underwater_depth, SCREEN_UV).r;
		float len = 1e4;
		vec3 p_o = p_near + d * len;
		if (depth > 0.0) {
			vec4 o_v = INV_PROJECTION_MATRIX * vec4(ndc, depth, 1.0);
			o_v /= o_v.w;
			p_o = (INV_VIEW_MATRIX * vec4(o_v.xyz, 1.0)).xyz;
			len = distance(p_o, p_near);
		}
		// Only the stretch under the water: past the surface the underside pass draws.
		float to_surface = d.y > 1e-4 ? z0 / d.y : 1e4;
		vec3 scene = texture(underwater_screen, SCREEN_UV).rgb;
		if (len <= to_surface) {
			// A surface under water: the water above it took part of its light on the way down.
			scene *= uw_light_at_depth(max(surface_height_world(p_o.xz, base_y) - p_o.y, 0.0));
		}
		float seg = min(len, to_surface);
		float jit = uw_jitter(FRAGCOORD.xy, TIME);
		ALBEDO = (scene * exp(-uw_sigma_t() * seg) + uw_inscatter_shadowed(p_near, z0, d, seg, jit) + uw_lamps(p_near, d, seg, jit)) * (1.0 - meniscus);
		ALPHA = 1.0;
	}
#endif
}
#else

void vertex() {
	v_roller = 0.0;
#if defined(BREAKER_LIP) && defined(BREAKER_LIP_GPU)
	// The ring this vertex belongs to, from its record: the same cross-section PhysXWaterSurface3D's CPU build
	// makes (a throw of u for tau_max, falling under gravity, riding the face below, sinking once landed).
	{
		int slot = int(UV2.x + 0.5);
		int idx = int(UV2.y + 0.5);
		ivec2 rc = ivec2((slot % 256) * 4, slot / 256);
		vec4 r0 = texelFetch(lip_rings_tex, rc, 0);
		vec4 r1 = texelFetch(lip_rings_tex, rc + ivec2(1, 0), 0);
		vec4 r2 = texelFetch(lip_rings_tex, rc + ivec2(2, 0), 0);
		vec4 r3 = texelFetch(lip_rings_tex, rc + ivec2(3, 0), 0);
		vec3 crest = r0.xyz;
		if (lip_root_on_surface && r0.w > -0.5) {
			// The surface's height at the crest as this frame draws it (the node's height plus surface_offset(),
			// read at the crest's rest point as _sample_height_at() reads its readbacks).
			crest.y = MODEL_MATRIX[3].y + surface_offset(crest.xz).y;
		}
		vec3 up = vec3(0.0, 1.0, 0.0);
		vec3 p = crest;
		vec3 n = up;
		float white = 0.0;
		float sheet_th = 0.0;
		vec3 dir = vec3(r1.x, 0.0, r1.y);
		int k = max(lip_samples, 1);
		bool splash = lip_splash && idx >= 2 * (k + 1);
		if (splash) {
			// The splash-up (Peregrine 1983; Bonmarin 1989; Erinin et al. 2023): water the landed jet throws back up
			// ahead of where it touched down. Parcels leave the touchdown point as it travels with the crest, each
			// rising as high as the crest the jet fell from (Bonmarin's first splash-up "can rise as high as the
			// original plunging crest elevation": vertical speed g tau_hit) and running ahead of the crest at 0.6 of
			// the jet's own lead (the splash toe at 1.25-1.37 of the crest's speed, the jet tip at 1.45-1.53: Erinin
			// et al. 2023, table 2 and 3). The sheet is where the parcels launched over the last splash_age are now.
			const float g = 9.81;
			int i2 = idx - 2 * (k + 1);
			bool outer_side = i2 <= k;
			int jj = outer_side ? i2 : 2 * k + 1 - i2;
			float f = float(jj) / float(k);
			float u = r1.z;
			float tau_hit = r1.w;
			float w0 = g * tau_hit;
			float span = min(r3.z, 2.0 * w0 / g);
			float th = r3.w * (1.0 - 0.5 * f);
			sheet_th = th;
			if (r0.w > 0.5 && span > 0.0 && th > 0.005) {
				float a = span * f;
				float v = 0.6 * u;
				vec3 land = crest + dir * (u * tau_hit) - up * (0.5 * g * tau_hit * tau_hit);
				p = land + dir * (v * a) + up * (w0 * a - 0.5 * g * a * a);
				n = normalize(dir * (w0 - g * a) - up * v);
				white = 1.0;
				if (!outer_side) {
					p -= n * max(th, 0.02);
					n = -n;
				}
			} else {
				p = vec3(uintBitsToFloat(0x7fc00000u)); // no splash on this ring: its triangles drop out
			}
		} else if (r0.w > 0.5) {
			const float g = 9.81;
			bool outer_side = idx <= k;
			int jj = outer_side ? idx : 2 * k + 1 - idx;
			float f = float(jj) / float(k);
			float u = r1.z;
			float tau = r1.w * f;
			// The jet's edge is never even: it runs out in tongues along the crest, until it lands.
			vec2 tongue = vec2(dot(crest.xz - grid_center, vec2(-dir.z, dir.x)), 0.5);
			tau *= 1.0 - 0.3 * (0.65 * foam_value_noise(tongue * vec2(1.1, 1.0)) + 0.35 * foam_value_noise(tongue * vec2(2.3, 1.0) + 9.0)) * (1.0 - smoothstep(0.75, 1.0, r2.w));
			float hc = r2.x;
			float sink = r2.y;
			float th = max(r2.z * (1.0 - 0.75 * f), 0.02);
			sheet_th = th;
			float grow = r2.w;
			white = clamp(0.05 + 0.75 * f * f * f * grow + sink, 0.0, 1.0);
			n = normalize(dir * (g * tau) + up * u);
			p = crest + dir * (u * tau) - up * (0.5 * g * tau * tau + sink * 0.8 * hc * f);
			float ph = min(u * tau / r3.x, 1.0) * PI;
			float face_y = crest.y - hc * (1.0 - pow(0.5 + 0.5 * cos(ph), r3.y));
			p.y = max(p.y, face_y + th + 0.03);
			if (!outer_side) {
				p -= n * th;
				p.y = max(p.y, face_y + 0.01);
				n = -n;
			}
		} else if (r0.w < -0.5) {
			p = vec3(uintBitsToFloat(0x7fc00000u)); // an empty slot: its triangles drop out
		}
		vec3 along = normalize(vec3(dir.z, 0.0, -dir.x) + vec3(1e-6, 0.0, 0.0));
		vec3 t = along - n * dot(n, along);
		t = dot(t, t) > 1e-8 ? normalize(t) : vec3(1.0, 0.0, 0.0);
		mat4 inv_model = inverse(MODEL_MATRIX);
		VERTEX = (inv_model * vec4(p, 1.0)).xyz;
		NORMAL = normalize((inv_model * vec4(n, 0.0)).xyz);
		TANGENT = normalize((inv_model * vec4(t, 0.0)).xyz);
		BINORMAL = cross(NORMAL, TANGENT);
		UV = vec2(white, sheet_th);
		// Thrown tau_v seconds ago, from where the crest stood then (r0.w - 1 is its speed): so the foam is carried
		// with the water of the sheet, and the crest leaves it behind.
		float out_v = splash || r0.w < 0.5 ? 0.0 : float(idx <= k ? idx : 2 * k + 1 - idx) / float(k);
		v_lip_sheet = vec4(crest.xz - dir.xz * ((r0.w - 1.0) * r1.w * out_v), dir.xz * (1.0 + out_v));
	}
#elif defined(BREAKER_LIP)
	v_lip_sheet = vec4((MODEL_MATRIX * vec4(VERTEX, 1.0)).xz, 1.0, 0.0);
#endif
#if defined(BREAKER_LIP)
	// UV: the lip's white water and its thickness; the vertex is where it is drawn.
	v_lip_thick = UV.y;
	v_lip = 1.0;
	v_rest_xz = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xz;
	v_drawn_xz = v_rest_xz;
	v_world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
	v_foam = UV.x;
#else
	v_lip = 0.0;
	if (COLOR.a < 0.5) {
		// A breaking lip (PhysXWaterSurface3D builds it in place), drawn with a
		// custom copy of this shader: COLOR.r is its white water.
		v_lip = 1.0;
		v_rest_xz = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xz;
		v_drawn_xz = v_rest_xz;
		v_world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
		v_foam = COLOR.r;
	} else {
	// Under path tracing too: a hit re-runs this on the captured rest pose.
	// The vertex's place in the open sea mesh, centred on the camera: its step there is the near step plus
	// the growth times its ring's half-size (the rings' steps grow geometrically).
	float ring_r = max(abs(VERTEX.x), abs(VERTEX.z));
	VERTEX += (inverse(MODEL_MATRIX) * vec4(mesh_offset.x, 0.0, mesh_offset.y, 0.0)).xyz;
	vec3 world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_rest_xz = world_pos.xz;
	v_drawn_xz = v_rest_xz;
	vec3 so = surface_offset(world_pos.xz);
	if (mesh_open) {
		// Only the waves this vertex step can carry (four steps a wavelength: the share of each cascade's band
		// far_shown() gives a pixel that size). Past that the far rings sample the chop too sparsely to draw it:
		// their vertices took it at random phases, as spikes whose faces caught the low sun in thin bright
		// posts along distant crests. The pixel's normal still has their slope, the roughness the rest
		// (Bruneton, Neyret and Holzschuch 2010).
		float r_core_g = mesh_near_step > 0.0 ? (mesh_core_step - mesh_near_step) / mesh_growth : 0.0;
		float vstep_g = ring_r < r_core_g ? mesh_near_step + mesh_growth * ring_r : (ring_r < mesh_core_half ? mesh_core_step : mesh_core_step + 0.15 * (ring_r - mesh_core_half));
		vec2 cuv_g = clamp((world_pos.xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
		vec3 lost = vec3(0.0);
		float l = 1.0 - far_shown(0, vstep_g);
		if (l > 0.0) {
			vec2 dd = ocean_tex(ocean_disp_tex, world_pos.xz).rg;
			lost += l * vec3(-choppiness * dd.x, ocean_tex(ocean_height_tex, world_pos.xz).r, -choppiness * dd.y);
		}
		if (wave_cascade_count > 1) {
			l = 1.0 - far_shown(1, vstep_g);
			if (l > 0.0) {
				vec2 dd = cascade_tex(cascade_disp_1, cascade_domain_1, world_pos.xz).rg;
				lost += l * vec3(-choppiness * dd.x, cascade_tex(cascade_height_1, cascade_domain_1, world_pos.xz).r, -choppiness * dd.y);
			}
		}
		if (wave_cascade_count > 2) {
			l = 1.0 - far_shown(2, vstep_g);
			if (l > 0.0) {
				vec2 dd = cascade_tex(cascade_disp_2, cascade_domain_2, world_pos.xz).rg;
				lost += l * vec3(-choppiness * dd.x, cascade_tex(cascade_height_2, cascade_domain_2, world_pos.xz).r, -choppiness * dd.y);
			}
		}
		if (wave_cascade_count > 3) {
			l = 1.0 - far_shown(3, vstep_g);
			if (l > 0.0) {
				vec2 dd = cascade_tex(cascade_disp_3, cascade_domain_3, world_pos.xz).rg;
				lost += l * vec3(-choppiness * dd.x, cascade_tex(cascade_height_3, cascade_domain_3, world_pos.xz).r, -choppiness * dd.y);
			}
		}
		so -= lost * fade_r(world_pos.xz, cuv_g);
	}
	VERTEX += so;
	v_drawn_xz = world_pos.xz + so.xz; // where the water is drawn: the rock contact foam sits there
	// The chop's own crest height (the two shortest cascades, from their own mean, as roller_crest()): a crest thin
	// enough to pass light is a wave of the chop, wherever the long swell under it puts it.
	v_crest = ocean_tex(ocean_height_tex, world_pos.xz).r + (wave_cascade_count > 1 ? cascade_tex(cascade_height_1, cascade_domain_1, world_pos.xz).r : 0.0);
	v_shore_crest = 0.0;
#ifdef WATER_HAS_SHORE_WAVES
	if (WF_SHORE_WAVES_ENABLED) {
		ShoreTrain s_first;
		ShoreTrain s_second;
		shore_trains(world_pos.xz, s_first, s_second);
		float s_eta = shore_profile(s_first, s_first.th).x + shore_profile(s_second, s_second.th).x;
		float s_white = shore_trains_white(s_first, s_second, world_pos.xz, vec2(0.0));
		vec4 s_a = texture(shore_wave_tex_a, clamp((world_pos.xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0)));
		float s_h = max(s_a.y, s_a.w);
		v_shore_crest = s_h > 0.05 ? clamp(s_eta / (0.5 * s_h), 0.0, 1.5) * (1.0 - smoothstep(0.2, 0.6, s_white)) : 0.0;
	}
#endif
	if (roller_strength > 0.0 && foam_crest_threshold > -50.0 && wave_cascade_count > 1) {
		vec2 rg;
		float rb;
		float rh = roller_height_grad(world_pos.xz, rg, rb);
		v_roller = rh / (0.4 * roller_strength); // the raise's share of its cap
		// Raised, and thrown a little ahead of the crest.
		VERTEX += (inverse(MODEL_MATRIX) * vec4(roller_dir.x * rh * 0.25, rh, roller_dir.y * rh * 0.25, 0.0)).xyz;
	}
#ifdef WATER_HAS_DETAIL
	if (WF_DETAIL_GEOMETRY && mesh_near_step > 0.0) {
		// The detail waves the step can carry without swimming (four steps a wavelength): the same share of
		// the band as the pixel's normal shows (docs/ideas/water.md "Camera-centred water mesh").
		float r_core = (mesh_core_step - mesh_near_step) / mesh_growth; // where the steps reach the core's
		float vstep = ring_r < r_core ? mesh_near_step + mesh_growth * ring_r : (ring_r < mesh_core_half ? mesh_core_step : mesh_core_step + 0.15 * (ring_r - mesh_core_half));
		float k_hi = PI / detail_texel;
		float carried = clamp(log(PI / (2.0 * vstep) / detail_k_min) / log(k_hi / detail_k_min), 0.0, 1.0);
		if (carried > 0.0) {
			vec2 cuv_r = clamp((world_pos.xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
			float fade = fade_r(world_pos.xz, cuv_r);
			float dh = cascade_tex(detail_height_tex, detail_domain, world_pos.xz).r;
			vec2 dd = -choppiness * cascade_tex(detail_disp_tex, detail_domain, world_pos.xz).rg;
			VERTEX += (inverse(MODEL_MATRIX) * vec4(dd.x, dh, dd.y, 0.0)).xyz * carried * fade;
		}
	}
#endif
	v_world_normal = vec3(0.0, 1.0, 0.0);
	v_foam = 0.0;
	// Per pixel, fragment() computes the normal and foam instead.
#ifdef WATER_HAS_VERTEX_NORMALS
	if (!WF_PER_PIXEL_NORMALS) {
		// Per-vertex: normal from central differences of the displaced
		// surface -- e is in world meters, small against the grids' cell
		// size.
		const float e = 0.2;
		// One call of surface_offset() in a loop: the path tracer runs vertex() in its hit shaders, whose compilers
		// inline every call (same values, same order).
		vec3 px1 = vec3(0.0);
		vec3 px0 = vec3(0.0);
		vec3 pz1 = vec3(0.0);
		vec3 pz0 = vec3(0.0);
		for (int k = 0; k < 4; k++) {
			vec2 q = k == 0 ? world_pos.xz + vec2(e, 0.0) : (k == 1 ? world_pos.xz - vec2(e, 0.0) : (k == 2 ? world_pos.xz + vec2(0.0, e) : world_pos.xz - vec2(0.0, e)));
			vec3 so_k = surface_offset(q);
			if (k == 0) {
				px1 = vec3(e, 0.0, 0.0) + so_k;
			} else if (k == 1) {
				px0 = vec3(-e, 0.0, 0.0) + so_k;
			} else if (k == 2) {
				pz1 = vec3(0.0, 0.0, e) + so_k;
			} else {
				pz0 = vec3(0.0, 0.0, -e) + so_k;
			}
		}
		vec3 tx = px1 - px0;
		vec3 tz = pz1 - pz0;
		v_world_normal = normalize(cross(tz, tx));
		v_foam = foam_at(world_pos.xz);
	}
#endif
	}
#endif
}

// How much another surface owns the water at the point (0: the sea's own), from the water clip capsules.
float water_clip_weight(vec2 p) {
	float w = 0.0;
	// Nearly all of a sea lies away from the capsules: no lookups there, in any of the passes that draw it.
	if (any(lessThan(p, water_clip_bounds.xy)) || any(greaterThan(p, water_clip_bounds.zw))) {
		return w;
	}
	for (int i = 0; i < water_clip_count; i++) {
		float cu = (float(i) + 0.5) / 32.0;
		vec4 sg = texture(water_clip_tex, vec2(cu, 0.25));
		vec2 ab = sg.zw - sg.xy;
		float t = dot(p - sg.xy, ab) / max(dot(ab, ab), 1e-6);
		vec4 r = texture(water_clip_tex, vec2(cu, 0.75));
		if (r.x < 0.0 && t < 0.0) {
			continue;
		}
		t = clamp(t, 0.0, 1.0);
		float rad = mix(abs(r.x), r.y, t);
		vec2 d = p - (sg.xy + ab * t);
		if (dot(d, d) < rad * rad) {
			w = max(w, mix(r.z, r.w, t));
		}
	}
	return w;
}

void fragment() {
	// Where another surface owns the water (water_clip_weight): raster blends the two by alpha, the path tracer
	// picks one surface per sample (its samples average the blend).
	float clip_w = water_clip_count > 0 ? water_clip_weight(v_rest_xz) : 0.0;
	bool clipped = clip_w > 0.0 && water_fade_noise(v_rest_xz) < clip_w;
#if !defined(RT)
	if (clip_w >= 1.0) {
		discard;
	}
#else
	// The path tracer's any-hit pass reads only the coverage (the shoreline cut-out) and the light the water lets
	// through to shadow rays: it skips the waves, foam and rings the closest hit shades with (NVIDIA's ray tracing
	// best practices: keep any-hit shaders minimal). Every ray crossing the sea ran the whole surface here before,
	// for each candidate: the camera's, each bounce's and each shadow ray's. The foam's share of the shadow comes
	// from the mesh's own foam (v_foam), the per-pixel lace being finer than a shadow shows.
	if (IN_ANY_HIT) {
		float ah_foam = clamp(v_foam, 0.0, 1.0);
		ALBEDO = mix(vec3(1.0), foam_color.rgb, ah_foam);
		SPECULAR = 0.5;
		METALLIC = 0.0;
		TRANSMISSION = 1.0 - ah_foam;
		IOR = 1.333;
		ABSORPTION = (pathtraced_absorption + sediment_absorption);
		SCATTERING = water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy);
		SCATTERING_ANISOTROPY = water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy);
#if defined(UNDERWATER_SURFACE)
		ALPHA = 0.0; // the path tracer has the real surface
		ALPHA_SCISSOR_THRESHOLD = 0.5;
#elif !defined(BREAKER_LIP) && !defined(WATER_RT_OPAQUE)
		vec2 ah_cuv = clamp((v_rest_xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
		float ah_depth = depth_r(v_rest_xz, ah_cuv);
		float ah_shore = 1.0;
		if (v_lip <= 0.5) {
#if !defined(WATER_RT_FULL_ANYHIT)
			// (rt_full_anyhit: the whole test everywhere, for timing the early out against it in one run.)
			// Water deeper than the edge can ever be pulled back (shore_signal()'s lowest value is the depth less
			// the swash's whole reach and edge jitter; its run-up only adds water) is whole here, exactly: the
			// open sea, which is nearly every candidate a ray meets, skips the waves, the noise and the swash.
			// The cut-out is the any-hit's only job, so the result is the same to the bit.
			if (!rt_full_anyhit && ah_depth >= shore_wave_activity * (swash_reach + swash_edge_breakup) + max(shore_edge_softness, 1e-3)) {
				ah_shore = 1.0e3;
			} else
#endif
			{
				ah_shore = shore_signal(v_rest_xz, water_time, ah_depth, solver_grid(swash_tex, shore_pattern_uv(v_rest_xz)).r, shore_wave(v_rest_xz).y);
			}
		}
		float ah_soft = max(shore_edge_softness, 1e-3) * mix(0.2, 1.0, smoothstep(-0.05, 0.1, ah_depth));
		ALPHA = clipped ? 0.0 : smoothstep(0.0, ah_soft, ah_shore);
		ALPHA_SCISSOR_THRESHOLD = 0.5;
#endif
	} else {
#endif
	// Draw only the side of the surface facing the camera's side of the
	// water: the top from above, the underside from below. The surface is
	// transparent and double-sided, and its triangles blend in mesh order,
	// not by distance -- so where it overlaps itself (the back of a crest
	// behind its front, far waves seen through near ones) the far side
	// painted over the near one as jagged translucent teeth, and the
	// pattern changed wherever the mesh order did, drawing a seam.
#if !defined(RT)
	bool camera_above = underwater_active ? !underwater_camera_below : CAMERA_POSITION_WORLD.y > MODEL_MATRIX[3].y + water_level;
#if defined(UNDERWATER_SURFACE)
	if (FRONT_FACING || camera_above) {
		discard;
	}
#else
	// With the camera under water the underside pass draws it. A breaking
	// lip is a closed sheet: both its sides are drawn.
	if ((FRONT_FACING != camera_above && v_lip < 0.5) || (underwater_active && !camera_above)) {
		discard;
	}
#endif
#endif
	// Across a lip's edges the vertex normals of its two sheets point apart and cancel: no direction there
	// (a NaN that the path tracer's filters would spread into squares), so those take the sheet's up.
	vec3 world_normal = v_world_normal;
	if (v_lip > 0.5) {
		float nl = length(v_world_normal);
		world_normal = nl > 1e-3 ? v_world_normal / nl : vec3(0.0, 1.0, 0.0);
	}
	// The still water's depth and how open the sea is where this water rests, read once: most of what follows asks.
	vec2 rest_uv = clamp((v_rest_xz - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0));
	float rest_depth = depth_r(v_rest_xz, rest_uv);
	float rest_fade = fade_r(v_rest_xz, rest_uv);
	ShoreTrain shore_first;
	ShoreTrain shore_second;
#ifdef WATER_SHORT_PIXEL
	vec3 shore_tx;
	vec3 shore_tz;
	bool shore_here = shore_trains_tangents(v_rest_xz, shore_first, shore_second, shore_tx, shore_tz);
#else
	bool shore_here = shore_trains(v_rest_xz, shore_first, shore_second);
#endif
	// The pixel's size on the water where it is drawn (the path tracer has no derivatives: full detail there).
	vec2 fw_drawn = fwidth(v_drawn_xz);
	float contact_footprint = max(max(fw_drawn.x, fw_drawn.y), 1e-4);
	float solid_foam = max(contact_foam_at(v_drawn_xz, contact_footprint), body_foam_at(v_drawn_xz, contact_footprint)); // against rock and bodies
	float foam = max(v_foam, solid_foam);
	float water_roughness = pathtraced_roughness;
#if defined(BREAKER_LIP)
	float lip_shown = 1.0;
	{
		// The lip's white water torn as the foam beside it is, drawn out the way the sheet is thrown, and the light
		// catching its bubbles and the ridges a jet runs out in.
		vec2 thrown = dot(v_lip_sheet.zw, v_lip_sheet.zw) > 1e-6 ? normalize(v_lip_sheet.zw) : vec2(1.0, 0.0);
#if defined(RT)
		float sheet_px = 0.002 * distance((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, CAMERA_POSITION_WORLD) + 0.002;
#else
		vec2 sheet_fw = fwidth(v_lip_sheet.xy);
		float sheet_px = max(max(sheet_fw.x, sheet_fw.y), 1e-4);
#endif
		// Toward the edge the jet breaks up: its foam opens, and past the last of its water only torn foam is left.
		float edge = smoothstep(0.55, 1.0, length(v_lip_sheet.zw) - 1.0);
		foam = wf_structure(v_lip_sheet.xy, v_foam * mix(0.75, 0.45, edge), sheet_px, thrown, 1.5, foam_detail_scale, foam_crisp);
		// The edge itself ends in tongues a few decimetres wide, each its own length.
		float side = dot(v_lip_sheet.xy - grid_center, vec2(-thrown.y, thrown.x));
		float run = dot(v_lip_sheet.xy - grid_center, thrown);
		float reach = mix(0.5, 1.05, smoothstep(0.28, 0.72, wf_fbm(vec2(side * 1.9, run * 0.6), WF_TABLE)));
		float past = length(v_lip_sheet.zw) - 1.0 - reach;
		lip_shown = (1.0 - smoothstep(-0.03, 0.05, past)) * mix(1.0, foam, smoothstep(-0.3, 0.0, past));
#if defined(BREAKER_LIP_GPU) && !defined(RT)
		// Where it leaves the crest the sheet still rides the sea's own surface, which is drawn under it: it comes in as
		// it parts from there (white water, which the crest throws, from the start). Seen from behind, its root stood on the
		// crest as a strip of sky.
		lip_shown *= mix(smoothstep(0.05, 0.4, length(v_lip_sheet.zw) - 1.0), 1.0, smoothstep(0.3, 0.8, v_foam));
#endif
		vec3 across = vec3(-thrown.y, 0.0, thrown.x);
		vec3 down = cross(across, world_normal);
		vec2 bump = wf_bubble_slope(v_lip_sheet.xy, sheet_px) * foam;
		vec3 tilt = across * dot(bump, vec2(-thrown.y, thrown.x)) + down * dot(bump, thrown);
		float ridge = dot(v_lip_sheet.xy - grid_center, vec2(-thrown.y, thrown.x)) * 6.0;
		float ridged = foam_value_noise(vec2(ridge + 0.1, 0.5)) - foam_value_noise(vec2(ridge - 0.1, 0.5));
		tilt += across * (ridged * 1.2 * (1.0 - clamp(sheet_px * 12.0 - 0.2, 0.0, 1.0)));
		world_normal = normalize(world_normal - tilt);
	}
#endif
	if (WF_PER_PIXEL_NORMALS && v_lip < 0.5) {
		// The pixel's longer side (along the view at grazing angles), so no band aliases there.
		float footprint_px = water_pixel_footprint(v_rest_xz, (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, CAMERA_POSITION_WORLD, PROJECTION_MATRIX, VIEWPORT_SIZE);
		vec4 der;
		float hidden_var;
		// The normal takes the bands the pixel shows; the foam reads the whole surface (its crests break as they are).
		vec4 der_n = ocean_deriv_filtered(v_rest_xz, footprint_px, der, hidden_var);
		vec3 disp = ocean_disp_all(v_rest_xz).rgb;
		foam = max(foam_at_with(v_rest_xz, der, disp, rest_fade, shore_trains_white(shore_first, shore_second, v_rest_xz, vec2(0.0))), solid_foam);
		der = der_n;
		{
			float a = pathtraced_roughness * pathtraced_roughness;
			water_roughness = sqrt(sqrt(a * a + hidden_var));
		}
#ifdef WATER_HAS_DETAIL
		if (WF_DETAIL_ENABLED) {
			// Shown while its shortest waves (two texels) cover a few pixels; beyond, their slope goes to the
			// roughness so the sea keeps its glitter without shimmering (Bruneton, Neyret and Holzschuch 2010).
			// A pixel shows the waves longer than two of its footprints: the share of the band (in log k, where
			// the slope variance lies evenly) from the band's start up to that.
			// The pixel's longer side (along the view at grazing angles), so the band never aliases there.
			float footprint = water_pixel_footprint(v_rest_xz, (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, CAMERA_POSITION_WORLD, PROJECTION_MATRIX, VIEWPORT_SIZE);
			float k_hi = PI / detail_texel;
			float shown = clamp(log(PI / (2.0 * footprint) / detail_k_min) / log(k_hi / detail_k_min), 0.0, 1.0);
			// Cat's paws: the gusts passing over the water roughen the short waves under them.
			float paw = water_cats_paw(v_rest_xz);
			if (shown > 0.0) {
				der += cascade_tex(detail_deriv_tex, detail_domain, v_rest_xz) * (shown * sqrt(paw));
			}
			// Beckmann/GGX: alpha^2 adds the slope variance; alpha = roughness^2.
			float a = pathtraced_roughness * pathtraced_roughness;
			water_roughness = sqrt(sqrt(a * a + hidden_var + detail_variance * paw * (1.0 - shown)));
		}
#endif
#ifdef WATER_SHORT_PIXEL
		world_normal = surface_normal_pixel(v_rest_xz, der, disp, rest_fade, rest_depth, shore_tx, shore_tz);
#else
		world_normal = surface_normal_pixel(v_rest_xz, der, disp, rest_fade, rest_depth, shore_first, shore_second);
#endif
		// Wherever the band rises (the vertices' share, interpolated), not only under foam: an aged lace hole
		// lifted onto the band's face showed as a dark notch with a hard rim.
		if (roller_strength > 0.0 && (foam > 0.05 || v_roller > 0.005)) {
			// The roller's churn per pixel (its lumps are finer than the mesh): its analytic slope.
			vec2 g;
			float fold;
			roller_height_grad(v_rest_xz, g, fold);
			world_normal = normalize(world_normal - vec3(g.x, 0.0, g.y));
			// The roller is fresh, churning foam right through: no aged lace holes in it.
			foam = max(foam, max(smoothstep(0.15, 0.6, fold), smoothstep(0.02, 0.2, v_roller)));
		}
		// Foam damps the short waves under it (the film's surface elasticity, as slicks do: Alpers and Huhnerfuss
		// 1989), so a sheet of foam keeps only the mesh's longer waves.
		{
			float nl = length(v_world_normal);
			vec3 smooth_n = nl > 1e-3 ? v_world_normal / nl : vec3(0.0, 1.0, 0.0);
			world_normal = normalize(mix(world_normal, smooth_n, clamp(foam, 0.0, 1.0)));
		}
		// The relief below reads the foam before its pixel step: the step's one-pixel jump would tilt the normal
		// hard over the rim and draw a dark outline round every patch and hole.
		float foam_soft = foam;
		if (foam_crisp > 0.0) {
			// Crisp at every distance: past a few metres the structure's detail is finer than a pixel and its
			// edge goes soft again, so the patch's edge is stepped once more at the pixel's own scale (the foam's
			// screen-space change, as signed-distance text is sharpened), keeping 0.8 of the soft value (haze).
			// The step spans about three pixels (fwidth is shared by each 2x2 quad, so a narrower step lands in
			// two-pixel blocks), so the rim is antialiased rather than stair-stepped where no temporal filter runs.
			float fwf = max(fwidth(foam), 1e-3);
			float stepped = clamp((foam - 0.3) / (3.0 * fwf) + 0.5, 0.0, 1.0);
#if !defined(RT)
			// Stepped up only as far as the foam reaches beside the pixel: a patch whose lace is finer than a pixel
			// holds its mean cover (the holes' share of open water), not a solid white sheet; a blurred edge, where
			// the foam changes fast, still steps up to the patch's full cover. (The path tracer has full detail,
			// already crisp: its foam is left as it was.)
			stepped *= min(foam + 2.0 * fwf, 1.0);
#endif
			foam = mix(foam, max(stepped, 0.8 * foam), foam_crisp);
		}
		if (foam > 0.01) {
			// The foam's bubbles tilt the normal under it: its grain catches the light.
			vec2 fw = fwidth(v_rest_xz);
			vec3 bn = foam_bubble_normal(v_rest_xz, max(fw.x, fw.y));
			world_normal = normalize(world_normal + vec3(bn.x, 0.0, bn.z) * foam * foam_grain_tilt);
		}
		// The foam as a skin on the water: its gradient over the surface (from the screen derivatives, solved for
		// world xz) tilts the normal, so the rims of patches and holes catch the sun on one side.
#if defined(RT)
		// The path tracer has no screen derivatives: central differences of the foam a couple of centimetres
		// apart (the waves' slopes held, as they barely change over that).
		if (foam_relief > 0.0 && foam > 0.01) {
			const float fe = 0.02;
			// The four samples through one call in a loop: the path tracer's compilers inline every call, and four
			// call sites were four copies of the whole foam in each hit shader (same values, same order).
			float f_px = 0.0;
			float f_mx = 0.0;
			float f_pz = 0.0;
			float f_mz = 0.0;
			for (int k = 0; k < 4; k++) {
				vec2 q = k == 0 ? v_rest_xz + vec2(fe, 0.0) : (k == 1 ? v_rest_xz - vec2(fe, 0.0) : (k == 2 ? v_rest_xz + vec2(0.0, fe) : v_rest_xz - vec2(0.0, fe)));
				float f = foam_at_with(q, der, disp, fade_r(q, clamp((q - grid_center) / ripple_domain_size + 0.5, vec2(0.0), vec2(1.0))), shore_trains_white(shore_first, shore_second, v_rest_xz, q - v_rest_xz));
				if (k == 0) {
					f_px = f;
				} else if (k == 1) {
					f_mx = f;
				} else if (k == 2) {
					f_pz = f;
				} else {
					f_mz = f;
				}
			}
			vec2 fg = vec2(f_px - f_mx, f_pz - f_mz) / (2.0 * fe);
			fg = clamp(fg * 0.03 * foam_relief, vec2(-1.2), vec2(1.2));
			world_normal = normalize(world_normal - vec3(fg.x, 0.0, fg.y));
		}
#else
		vec2 rdx = dFdx(v_rest_xz);
		vec2 rdy = dFdy(v_rest_xz);
		float fdx = dFdx(foam_soft);
		float fdy = dFdy(foam_soft);
		float rdet = rdx.x * rdy.y - rdx.y * rdy.x;
		if (foam_relief > 0.0 && abs(rdet) > 1e-12) {
			vec2 fg = vec2(rdy.y * fdx - rdx.y * fdy, rdx.x * fdy - rdy.x * fdx) / rdet;
			fg = clamp(fg * 0.03 * foam_relief, vec2(-1.2), vec2(1.2));
			world_normal = normalize(world_normal - vec3(fg.x, 0.0, fg.y));
		}
#endif
	}
	// Raindrop rings (rain_ripples(), docs/ideas/rain.md): the rain here (its share at the weather's reference
	// ground height), its rings in the normal, its impacts finer than the pixel in the roughness. Foam damps them,
	// as it damps the short waves.
	if (rain_rings && rain_possible && v_lip < 0.5) {
		float rr_rate = weather_rainfall_at(vec3(v_drawn_xz.x, weather_precip_phase.w, v_drawn_xz.y));
		if (rr_rate > 0.0) {
#if defined(RT)
			float rr_fp = 0.0; // the path tracer has no derivatives: full detail
#else
			vec2 rr_fw = fwidth(v_drawn_xz);
			float rr_fp = max(max(rr_fw.x, rr_fw.y), 1e-5);
#endif
			vec3 rr = rain_ripples(v_drawn_xz, TIME, rr_rate, rr_fp) * (1.0 - clamp(foam, 0.0, 1.0));
			world_normal = normalize(world_normal - vec3(rr.x, 0.0, rr.y));
			water_roughness = rain_ripple_roughness(water_roughness, rr.z);
		}
	}
#if defined(UNDERWATER_SURFACE) && defined(RT)
	ALPHA = 0.0; // the path tracer has the real surface
	ALPHA_SCISSOR_THRESHOLD = 0.5;
#elif defined(UNDERWATER_SURFACE)
	// The surface from below (Crest's ApplyReflectionUnderwater, exact Fresnel): the world above through
	// Snell's window, refracted, and past the critical angle (48.6 degrees) a mirror of the water's own
	// in-scattered light (total internal reflection); then the fog of the water between.
	vec3 p_w = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	vec3 cam = CAMERA_POSITION_WORLD;
	vec3 d = normalize(p_w - cam);
	vec3 n_w = -world_normal; // the underside faces down
	if (dot(n_w, d) > 0.0) {
		n_w = -n_w;
	}
	float fresnel = uw_fresnel_from_below(clamp(dot(-d, n_w), 0.0, 1.0));
	float dist = distance(p_w, cam);
	vec3 from_above = underwater_sky_radiance;
	if (fresnel < 1.0) {
		vec3 t = normalize(refract(d, n_w, 1.333));
		// The refracted ray read off the screen where it meets what is behind the surface (its depth
		// straight behind; sky: far); off screen, the sky's radiance.
		float reach = 200.0;
		float depth_bg = texture(underwater_depth, SCREEN_UV).r;
		if (depth_bg > 0.0) {
			vec4 bg_v = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, depth_bg, 1.0);
			reach = clamp(length(bg_v.xyz / bg_v.w) - length(VERTEX), 0.5, 200.0);
		}
		vec4 clip = PROJECTION_MATRIX * VIEW_MATRIX * vec4(p_w + t * reach, 1.0);
		if (clip.w > 0.0) {
			vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
			vec2 inside2 = smoothstep(vec2(0.0), vec2(0.04), uv) * smoothstep(vec2(0.0), vec2(0.04), 1.0 - uv);
			from_above = mix(underwater_sky_radiance, texture(underwater_screen, clamp(uv, vec2(0.0), vec2(1.0))).rgb, inside2.x * inside2.y);
		}
	}
	// The mirror below: the reflected ray marched across the screen (a short screen-space reflection)
	// to what it meets under the water, seen through the water between; else the water's own light.
	vec3 r = reflect(d, n_w);
	vec3 mirrored = uw_inscatter(0.0, r, 1e4);
	if (fresnel > 0.02) {
		float t_prev = 0.0;
		for (int i = 1; i <= 16; i++) {
			float t = 0.25 * pow(1.3, float(i)); // 0.3 m to 17 m
			vec3 q = p_w + r * t;
			vec4 qc = PROJECTION_MATRIX * VIEW_MATRIX * vec4(q, 1.0);
			if (qc.w <= 0.0) {
				break;
			}
			vec2 quv = qc.xy / qc.w * 0.5 + 0.5;
			if (any(lessThan(quv, vec2(0.0))) || any(greaterThan(quv, vec2(1.0)))) {
				break;
			}
			float scene_depth = texture(underwater_depth, quv).r;
			// Reverse Z: the ray point is behind what the screen shows there.
			if (scene_depth > qc.z / qc.w) {
				vec4 sv = INV_PROJECTION_MATRIX * vec4(quv * 2.0 - 1.0, scene_depth, 1.0);
				vec3 hit = (INV_VIEW_MATRIX * vec4(sv.xyz / sv.w, 1.0)).xyz;
				float t_hit = distance(hit, p_w);
				// Thickness test: a hit far behind the step is something else in front.
				if (t_hit < t + (t - t_prev) * 2.0 + 0.5) {
					float z_hit = max(MODEL_MATRIX[3].y + water_level - hit.y, 0.0);
					vec3 seen = texture(underwater_screen, quv).rgb * uw_light_at_depth(z_hit);
					vec2 edge = smoothstep(vec2(0.0), vec2(0.06), quv) * smoothstep(vec2(0.0), vec2(0.06), 1.0 - quv);
					mirrored = mix(mirrored, seen * exp(-uw_sigma_t() * t_hit) + uw_inscatter(0.0, r, t_hit), edge.x * edge.y);
				}
				break;
			}
			t_prev = t;
		}
	}
	// The world above, seen from under the water, crowded into Snell's window: its radiance n squared higher than in
	// the air (the n-squared law of radiance; water_clear_through_ex() takes it back out for an eye above the water).
	vec3 surf = from_above * (1.0 - fresnel) * (1.333 * 1.333) + mirrored * fresnel;
	// Foam from below: a lit, rough layer that lets little through.
	surf = mix(surf, foam_color.rgb * (underwater_sky_radiance + underwater_sun_irradiance * sun_visibility(p_w) / PI) * 0.5, foam * 0.85);
	float z_cam = max(MODEL_MATRIX[3].y + water_level - cam.y, 0.0);
	float jit = uw_jitter(FRAGCOORD.xy, TIME);
	ALBEDO = surf * exp(-uw_sigma_t() * dist) + uw_inscatter_shadowed(cam, z_cam, d, dist, jit) + uw_lamps(cam, d, dist, jit);
	ALPHA = 1.0;
#else
	// unshaded + a small self-contained, bounded normal-based shading term --
	// NOT Godot's real diffuse/specular PBR response. Real root cause of the
	// "whitewash": this material used render_mode diffuse_burley,
	// specular_schlick_ggx, so it got its own full sun+ambient PBR light
	// response computed as if fully opaque, and THAT result was then alpha-
	// blended on top of the floor's OWN independently-lit PBR response.
	// Alpha blending two independently, fully-lit PBR surfaces in linear HDR
	// sums MORE light than either surface alone before the single tonemap
	// pass sees it -- exceeding any reasonable reference white, regardless
	// of how dark either material's own albedo is on its own (confirmed:
	// the bare floor alone renders correctly; only the blended combination
	// blows out). Going unshaded removes the water from that PBR light
	// budget entirely -- only the floor is now really lit by the scene, and
	// the water contributes a fixed, self-bounded tint on top of it.
	vec3 n = normalize((VIEW_MATRIX * vec4(world_normal, 0.0)).xyz);
	// Fixed, hardcoded pseudo-light direction -- not a real scene light, just
	// a bounded shaping term so wave normals still visibly modulate the
	// water's own tint (the whole reason per-vertex normals were added this
	// session in the first place), capped to a small multiplier so it can
	// never itself become a source of overexposure.
	float ndotl = clamp(dot(n, vec3(0.3, 0.85, 0.4)), 0.0, 1.0);
	// A breaking lip stands clear of the shore's film: none of the waterline's foam, rim or cut-out.
	// Everything that reads shore has reached its deep value by 0.6 m or four times the edge's softness, and the edge is
	// pulled back by no more than the swash's reach and jitter: past that depth the waves, noise and swash that shape
	// the edge change nothing, and are skipped (as the path tracer's any-hit does).
	bool shallow_here = rest_depth < shore_wave_activity * (swash_reach + swash_edge_breakup) + max(0.6, 4.0 * max(shore_edge_softness, 1e-3));
	bool at_edge = shallow_here && v_lip <= 0.5;
	vec4 swash = shallow_here ? solver_grid(swash_tex, shore_pattern_uv(v_rest_xz)) : vec4(0.0);
	float shore = v_lip > 0.5 ? 1.0 : (at_edge ? shore_signal(v_rest_xz, water_time, rest_depth, swash.r, shore_profile(shore_first, shore_first.th).x + shore_profile(shore_second, shore_second.th).x) : rest_depth);
	// Shore foam belongs to the moving edge: full at it, thinning over the
	// next ~0.6 m of depth, so the white sheet scallops with the edge instead
	// of filling the band. (Whitecaps are left alone.)
	if (at_edge) {
		foam = max(foam, shore_foam_at(v_rest_xz, contact_footprint) * (1.0 - smoothstep(0.02, 0.6, shore)));
	}
	// Bright rim right behind the moving edge, broken into lace.
	// Over dry sand the swash film is only as thick as the run-up's excess
	// over the sand -- a few cm -- so it fades in over a fifth of the
	// softness there, or the uprush would barely show.
	float soft = max(shore_edge_softness, 1e-3) * mix(0.2, 1.0, smoothstep(-0.05, 0.1, rest_depth));
	// The last few cm of the film drape over the sand grains and ripple marks instead of lying flat over them: its
	// reflection roughens toward the wet sand's sheen as it thins (a mirror cut off at the waterline otherwise, a hard
	// edge under the path tracer, whose film ends at a cut-out).
	float edge_rough = mix(max(water_roughness, 0.32), water_roughness, smoothstep(soft * 0.5, soft * 4.0, shore));
	if (at_edge) {
		float rim = smoothstep(0.0, soft * 0.5, shore) * (1.0 - smoothstep(soft * 0.6, soft * 2.2, shore));
		rim *= shore_rim_strength * shore_wave_activity * (0.55 + 0.45 * foam_value_noise(v_rest_xz * 6.0 * shore_detail_scale));
		// The bore's white front belongs to the uprush (swash a: climbing); the backwash drains as a clear film, which
		// the rim drawn over every thin film turned into an opaque grey sheet.
		rim *= swash.a;
		foam = max(foam, rim * (1.0 - v_lip));
	}
	float shallow = (1.0 - rest_fade) * shallow_tint;
	vec3 base_rgb = mix(water_color.rgb, shallow_color.rgb, shallow) * mix(0.75, 1.15, ndotl);
	vec3 unlit_rgb = base_rgb;
#if !defined(RT)
	// Lit by the sky here and by the sun through light() (shadowed), as the foam beside it is.
	base_rgb *= water_raster_body_light();
#endif
	float base_a = mix(water_color.a, shallow_color.a, shallow);
	// Thin water is clear: the swash film and the last few cm at the edge let
	// the sand show through, turning opaque by ~25 cm of depth.
	base_a *= mix(0.4, 1.0, smoothstep(0.0, 0.25, shore));
#if !defined(RT)
	// The seabed fades with depth (Beer-Lambert, the path tracer's own absorption): light from it crosses the water
	// down and back up along the view. Without it, a shelf deepening to 17 m stayed visible as a pale band out to the
	// end of the measured seabed, where it stopped in a straight line against the open sea.
	{
		vec3 p_w = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		float mu = max(abs(normalize(p_w - CAMERA_POSITION_WORLD).y), 0.05);
		float sigma = dot((pathtraced_absorption + sediment_absorption), vec3(1.0 / 3.0));
		float bed = max(rest_depth, 0.0);
		base_a = mix(1.0, base_a, exp(-sigma * bed * (1.0 + 1.0 / mu)));
	}
#endif
	// Clear water: the scene behind, through the medium, in place of the tint and its blend.
	bool clear = false;
#if !defined(RT) && !defined(BREAKER_LIP)
	clear = clear_water && camera_above && v_lip < 0.5;
	if (clear) {
		vec3 p_s = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		float bed_d = rest_depth;
		float z_bed = bed_d < 999.0 ? max(bed_d + p_s.y - (MODEL_MATRIX[3].y + water_level), 0.0) : -1.0;
		vec3 seen;
		vec3 bed_p;
		float sun_share;
		vec3 amb;
		base_rgb = water_clear_through_ex(clear_screen, clear_depth, p_s, normalize(p_s - CAMERA_POSITION_WORLD), world_normal, SCREEN_UV, z_bed, (pathtraced_absorption + sediment_absorption), water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), underwater_sun_direction, underwater_sun_irradiance, underwater_sky_radiance, water_jitter(FRAGCOORD.xy, TIME), PROJECTION_MATRIX, VIEW_MATRIX, INV_PROJECTION_MATRIX, INV_VIEW_MATRIX, false, seen, bed_p, sun_share, amb, EXPOSURE);
		if (raster_lamp_count > 0) {
			// Lamps above or in the water: their light on the bed put right, and their beams in the water.
			vec3 st_w = pathtraced_absorption + sediment_absorption + water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy);
			float lvl = MODEL_MATRIX[3].y + water_level;
			base_rgb += seen * water_lamp_bed(bed_p, lvl, st_w, amb);
			vec3 t_w = refract(normalize(p_s - CAMERA_POSITION_WORLD), world_normal, 1.0 / 1.333);
			if (dot(t_w, t_w) > 1e-6) {
				base_rgb += water_lamp_beams(p_s, t_w, distance(p_s, bed_p), lvl, st_w, water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), water_jitter(FRAGCOORD.xy, TIME));
			}
		}
		if (caustics_on && sun_share > 0.0) {
			// The bed point back up its refracted sun ray to the surface, then down it to the map's reference
			// depth: where the map holds that ray's light (a bed at the reference depth reads its own point).
			vec3 r = underwater_sun_direction;
			float z = max(MODEL_MATRIX[3].y + water_level - bed_p.y, 0.0);
			vec3 l = bed_p + r * (caustics_ref_depth - z / max(-r.y, 0.05)) - caustics_origin;
			vec2 cuv = vec2(dot(l, caustics_right), dot(l, caustics_up)) / caustics_half_extent * 0.5 + 0.5;
			if (all(greaterThan(cuv, vec2(0.0))) && all(lessThan(cuv, vec2(1.0)))) {
				vec2 c = solver_tex(caustics_tex, cuv).rg;
				float e = c.r + (1.0 - clamp(c.g, 0.0, 1.0)); // the dry share of the texel lit evenly
				// Faded out at the map's edge and on beds far below the reference depth, where the sun's
				// half-degree disc blurs the real pattern away (the map holds one depth's sharpness).
				vec2 edge = min(cuv, 1.0 - cuv);
				float zr = caustics_ref_depth * max(-r.y, 0.05);
				e = mix(1.0, e, smoothstep(0.0, 0.08, min(edge.x, edge.y)) * (1.0 - smoothstep(3.0 * zr, 8.0 * zr, z)));
				// And over the last eighth of the grid the map is drawn from, where its light entered the water: the map
				// spans further than that grid (room for the refracted shift), and the pattern stopped at the grid's edge
				// in a straight line across the bed.
				vec2 x_in = abs(bed_p.xz - r.xz * (z / max(-r.y, 0.05)) - caustics_origin.xz);
				e = mix(1.0, e, 1.0 - smoothstep(0.875 * caustics_grid_half, caustics_grid_half, max(x_in.x, x_in.y)));
				// Only the sun that reached the bed (its shadow is already in the bed's colour).
				float vis = dot(sun_visibility(bed_p), vec3(1.0 / 3.0));
				base_rgb += seen * sun_share * vis * (e - 1.0);
			}
		}
		unlit_rgb = vec3(0.0); // its sun is already in it, shadowed
		base_a = 1.0;
	}
#endif
#if !defined(RT) && defined(BREAKER_LIP)
	if (clear_water && camera_above) {
		// The lip is a sheet of the same water, not a painted ribbon: what lies behind shows through as much of it as the
		// view crosses, each of its two faces standing for half. Its flat tint read as bright blue strips over silty surf.
		vec3 p_s = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 v_in = normalize(p_s - CAMERA_POSITION_WORLD);
		float cos_in = sqrt(1.0 - (1.0 - pow(dot(v_in, world_normal), 2.0)) / (1.333 * 1.333)); // refracted
		float through;
		vec3 light_in = water_sheet_light(pathtraced_absorption + sediment_absorption, water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), v_in, underwater_sun_direction, underwater_sun_irradiance * sun_visibility(p_s), underwater_sky_radiance, 0.5 * v_lip_thick / cos_in, through);
		base_a = max(1.0 - through, 1e-3);
		base_rgb = light_in / base_a;
		unlit_rgb = vec3(0.0); // its sun is already in it
	}
#endif
	// The bubble plume under whitecaps, glowing through the water above it.
	float bubbles = 0.0;
	if (bubble_strength > 0.0 && v_lip < 0.5 && CAMERA_POSITION_WORLD.y > MODEL_MATRIX[3].y + water_level) {
		vec3 p_b = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		bubbles = bubbles_under(v_rest_xz, normalize(p_b - CAMERA_POSITION_WORLD), world_normal) * rest_fade;
#if !defined(RT)
		// Both the sky's part (base_rgb) and the sun's, which light() adds from unlit_rgb (zero for clear water,
		// whose sun is already in base_rgb).
		float bk = clamp(bubbles * bubble_strength, 0.0, 0.85);
		base_rgb = mix(base_rgb, bubble_color * water_raster_body_light(), bk);
		unlit_rgb = mix(unlit_rgb, bubble_color * step(1e-6, dot(unlit_rgb, vec3(1.0))), bk);
#endif
	}
	ALBEDO = mix(base_rgb, foam_color.rgb, foam);
	float water_a = mix(base_a, foam_color.a, foam) * smoothstep(0.0, soft, shore);
	// Wet sand under and behind the swash: blended in where the water is
	// thin or gone, so it shows through the film and lingers after it.
	// Noise eats into the wet edge, so it dries back ragged rather than
	// along a clean line.
	vec2 wp = v_rest_xz * shore_detail_scale;
	float wet = 0.0;
	if (rest_depth < 0.35) {
		float wn = 0.6 * foam_value_noise(wp * 1.7) + 0.4 * foam_value_noise(wp * 5.3 + 7.0);
		wet = clamp((swash.g - 0.35 * wn) / 0.65, 0.0, 1.0);
	}
	// Only where sand is near the surface: under deeper water the "wet" flag
	// is meaningless, and blending it there tinted and roughened all deep
	// water -- which showed as a seam past the simulated square, where the
	// mirrored patterns bring dry beach (not wet) out over the open sea.
	wet *= (1.0 - smoothstep(0.05, 0.35, rest_depth)) * (1.0 - v_lip);
	float wet_a = wet * wet * (3.0 - 2.0 * wet) * wet_sand_color.a * (1.0 - water_a);
#if defined(RT)
	// Both faces bound the water: the top enters it, the underside leaves it
	// (the path tracer tracks the medium between them). Foam is an opaque,
	// rough white layer on top; where the swash has left the sand, no surface.
	NORMAL = normalize((VIEW_MATRIX * vec4(world_normal, 0.0)).xyz);
	if (!FRONT_FACING) {
		// Met from below (a path leaving the water, or a camera under it): the normal faces the ray, as the
		// engine's own NORMAL does on a back face before this code replaces it. Left facing up, the refraction
		// out saw the ray arrive from behind the surface and dropped it: no sky reached the water, and a rock's
		// shade on the sea went black.
		NORMAL = -NORMAL;
	}
	float rt_rough = water_roughness;
	if (FRONT_FACING) {
		// The pixel's hidden slopes (alpha^2 = 2 sigma^2 per axis, as in water_raster_reflect_ex()): one facet per
		// path, drawn from the Gaussian and weighted by the area it turns toward the ray (rejection), so the
		// passes average to Bruneton, Neyret and Holzschuch's filtered sea, as raster draws it. A GGX lobe of
		// the same variance reflects about a third less of the sky at a grazing view (its steep tail turns the
		// facets the eye sees toward it, lowering their Fresnel). Faded out toward the swash's rough edge.
		float a_base = max(pathtraced_roughness, pathtraced_glint_roughness);
		a_base *= a_base;
		float a_tot = water_roughness * water_roughness;
		float slope_var = max(a_tot * a_tot - a_base * a_base, 0.0) * smoothstep(soft * 0.5, soft * 4.0, shore);
		if (slope_var > 1e-8) {
			vec3 nn = NORMAL;
			float nv0 = dot(nn, VIEW);
			vec3 tv = VIEW - nn * nv0;
			float tl = length(tv);
			tv = tl > 1e-5 ? tv / tl : normalize(cross(nn, vec3(0.0, 0.0, 1.0) + vec3(0.3, 0.0, 0.0)));
			vec3 bv = cross(nn, tv);
			float sigma = sqrt(0.5 * slope_var);
			uvec3 hb = floatBitsToUint(VERTEX) ^ uvec3(floatBitsToUint(TIME) * 747796405u);
			uint st = water_rt_hash(hb.x ^ water_rt_hash(hb.y ^ water_rt_hash(hb.z)));
			for (int k = 0; k < 6; k++) {
				st = water_rt_hash(st);
				float u1 = max(float(st >> 8u) / 16777216.0, 1e-7);
				st = water_rt_hash(st);
				float u2 = float(st >> 8u) / 16777216.0;
				st = water_rt_hash(st);
				float u3 = float(st >> 8u) / 16777216.0;
				float rad = sigma * sqrt(-2.0 * log(u1));
				vec2 sl = rad * vec2(cos(2.0 * PI * u2), sin(2.0 * PI * u2));
				// Unnormalized facet normal n + s: its projected area toward the ray is linear in the slope.
				float w = nv0 + sl.x * tl;
				if (w > 0.0 && u3 * (nv0 + abs(sl.x) * tl) < w) {
					NORMAL = normalize(nn + sl.x * tv + sl.y * bv);
					rt_rough = sqrt(a_base);
					break;
				}
			}
		}
		// A facet turned away from the ray cannot be what it meets: at a grazing view the waves in front hide
		// it (masking). The per-pixel normal carries waves the coarse far rings do not, so there it can face
		// away, and the reflected ray went down into the water, a black band toward the horizon that raster's
		// filtered far sea does not have. It is turned until it faces the ray a little (as Unreal and Frostbite
		// bend shading normals that face away from the view).
		float nv = dot(NORMAL, VIEW);
		if (nv < 0.08) {
			NORMAL = normalize(NORMAL + VIEW * (0.08 - nv));
		}
	}
	ALBEDO = mix(vec3(1.0), foam_color.rgb, foam);
	ROUGHNESS = mix(mix(max(water_roughness, 0.32), rt_rough, smoothstep(soft * 0.5, soft * 4.0, shore)), 0.8, foam);
	SPECULAR = 0.5;
	METALLIC = 0.0;
	TRANSMISSION = 1.0 - foam;
	IOR = 1.333;
	ABSORPTION = (pathtraced_absorption + sediment_absorption);
	SCATTERING = water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy) + vec3(bubble_scattering * bubbles * bubble_strength);
	SCATTERING_ANISOTROPY = water_medium_g(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy);
#if !defined(BREAKER_LIP) && !defined(WATER_RT_OPAQUE)
	// A lip is water wherever it is (the shore cut-out belongs to the swash film). It writes no alpha at
	// all: an alpha-tested material is also cut by the any-hit pass, which does not see the lip's varyings.
	ALPHA = clipped ? 0.0 : smoothstep(0.0, soft, shore);
	ALPHA_SCISSOR_THRESHOLD = 0.5;
#endif
#else
	// Open water keeps its own bounded look above (no PBR light on it, which is what blew out when it was
	// lit as a whole and blended over the lit floor): it goes to EMISSION. Foam (whitecaps, shore foam, the
	// rim) and wet sand are rough diffuse surfaces: they go to ALBEDO and take the scene's lights, shadows
	// and sky, so a whitecap under a cloud shadow or in the evening no longer glows (the path tracer
	// already lit them; docs/ideas/water.md "Step 4f", raster lighting). Same split as PhysXRiver3D's.
	float a0 = water_a + wet_a;
	float inv_a0 = 1.0 / max(a0, 1e-4);
	vec3 open_rgb = base_rgb * (1.0 - foam) * water_a * inv_a0;
	vec3 open_unlit = unlit_rgb * (1.0 - foam) * water_a * inv_a0;
	vec3 lit_rgb = (foam_color.rgb * foam * water_a + wet_sand_color.rgb * wet_a) * inv_a0;
	vec4 refl = vec4(open_rgb, a0);
	// The sun's share (body light and glitter) goes through light(), so the water takes the scene's shadows.
	vec3 sun_body = water_raster_lit() ? open_unlit / PI : vec3(0.0);
	vec4 sun_glint = vec4(0.0, 1.0, 0.0, 0.0);
	float sun_a2 = 1.0;
	if (camera_above) {
		// Open water reflects; foam and dry sand are rough.
		vec3 sky_part;
		float sky_f;
		float mirror = smoothstep(0.0, soft, shore) * (1.0 - foam);
#if defined(BREAKER_LIP)
		// Only the face turned to the eye mirrors the sky; the sheet's other face is seen from within.
		mirror *= smoothstep(-0.02, 0.05, dot(world_normal, normalize(CAMERA_POSITION_WORLD - (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz)));
#endif
		refl = water_raster_reflect_ex(open_rgb, a0, world_normal, (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, CAMERA_POSITION_WORLD, mirror, edge_rough, open_unlit, sun_body, sun_glint, sun_a2, sky_part, sky_f);
		if (screen_reflections) {
			if (raster_reflections) {
				// The scene in the mirror where the screen holds it (a stack, a cliff, a hull, the far shore), the sky
				// elsewhere (docs/ideas/water.md "the scene mirrored in raster water").
				refl = water_screen_over_sky(clear_screen, clear_depth, refl, sky_part, sky_f, n, VERTEX, water_jitter(FRAGCOORD.xy, TIME), 4000.0, PROJECTION_MATRIX, INV_PROJECTION_MATRIX, EXPOSURE);
			} else {
				refl = water_screen_reflect(clear_screen, clear_depth, refl, n, VERTEX, SCREEN_UV, mirror, water_jitter(FRAGCOORD.xy, TIME), PROJECTION_MATRIX, INV_PROJECTION_MATRIX, EXPOSURE);
			}
		}
	}
	wr_sun_body = sun_body;
	v_wave_through = 1.0;
	if (wave_shadows && raster_reflections && v_lip < 0.5) {
		vec3 to_sun = -normalize(raster_sun_travel);
		// Only where the sun shows on the surface: on foam and wet sand, on water that is not clear, and in the glitter,
		// whose Beckmann lobe (water_raster_sun_light) is past exp(-7) of its peak elsewhere. Clear water's own light
		// has its shadows already.
		vec3 to_eye = normalize(CAMERA_POSITION_WORLD - (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz);
		float nh = dot(sun_glint.xyz, normalize(to_sun + to_eye));
		bool glitters = sun_glint.w > 0.0 && dot(sun_glint.xyz, to_sun) > 0.0 && nh > 0.0 && 1.0 - nh * nh < 7.0 * sun_a2 * nh * nh;
		bool lit = foam * water_a + wet_a > 0.004 || dot(sun_body, vec3(1.0)) > 1e-4;
		if (to_sun.y > 0.01 && (glitters || lit)) {
			vec3 p0 = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
			float base_y = MODEL_MATRIX[3].y;
			// Far enough for the ray to climb 2.5 m (a high crest's reach above a trough), at most 25 m.
			float reach = min(2.5 / to_sun.y, 25.0);
			const int WS = 6;
			// Steps placed on a square law (dense by the pixel, where the nearby ripples shade it, sparse far out)
			// at fixed midpoints: smooth in position, so a still frame shows no per-pixel jitter pattern.
			float inside = 0.0;
			// The ray only climbs: past the highest water it can meet, the steps left add nothing (as a heightfield's
			// maximum mipmaps end a ray, Tevs et al. 2008). Never closer than the ripples beside the pixel, so
			// the film running up a beach, over all of that, still shades itself.
			float top = surface_top + (in_wake(p0.xz) || in_wake(p0.xz + to_sun.xz * reach) ? wake_top : 0.0);
#ifdef WATER_HAS_SHORE_WAVES
			if (WF_SHORE_WAVES_ENABLED) {
				// Each reading holds for 6.5 m round it: the two cover the whole march.
				vec2 at_a = (p0.xz + to_sun.xz * reach * 0.25 - grid_center) / ripple_domain_size + 0.5;
				vec2 at_b = (p0.xz + to_sun.xz * reach * 0.75 - grid_center) / ripple_domain_size + 0.5;
				top += max(texture(shore_wave_tex_c, clamp(at_a, vec2(0.0), vec2(1.0))).w, texture(shore_wave_tex_c, clamp(at_b, vec2(0.0), vec2(1.0))).w);
			}
#endif
			top = base_y + max(top, p0.y - base_y + 0.2);
			for (int i = 0; i < WS; i++) {
				float u0 = float(i) / float(WS);
				float u1 = float(i + 1) / float(WS);
				float dt = reach * (u1 * u1 - u0 * u0);
				float um = (u0 + u1) * 0.5;
				vec3 q = p0 + to_sun * (reach * um * um + 0.05);
				if (q.y >= top) {
					break;
				}
				float h = base_y + wave_height_near(q.xz, p0.xz - v_rest_xz, rest_fade, shore_here, shore_first, shore_second);
				inside += clamp((h - q.y) / max(to_sun.y * dt, 1e-3), 0.0, 1.0) * dt;
			}
			float sig = dot(uw_sigma_t(), vec3(1.0 / 3.0));
			v_wave_through = exp(-sig * inside);
			sun_glint.w *= exp(-6.0 * inside);
		}
	}
	wr_sun_glint = sun_glint;
	wr_sun_a2 = sun_a2;
	{
		// The light a crest passes on: the water's single-scattering albedo (what scatters of what it meets), over
		// the open water only (foam and sand take their own light), in the thin top third of the high crests
		// (Atlas's height term, made relative to the chop's own rms height so it holds from a calm to a gale).
		vec3 albedo = max(water_medium_scattering(pathtraced_scattering, sediment_scattering, pathtraced_scattering_anisotropy), vec3(0.0)) / max(uw_sigma_t(), vec3(1e-4));
		float above = smoothstep(1.5, 2.5, v_crest / max(crest_sigma, 0.02));
		above = max(above, smoothstep(0.35, 1.0, v_shore_crest));
		wr_crest = crest_glow * 2.0 * albedo * above * (1.0 - foam) * water_a * inv_a0 * smoothstep(0.0, soft, shore) * (1.0 - v_lip);
	}
	// The reflection is linear in the colour: the lit part keeps what the surface let through (1 - F).
	float through = a0 < 0.9999 ? clamp((1.0 - refl.a) / (1.0 - a0), 0.0, 1.0) : 1.0;
	float lit_w = clamp((foam * water_a + wet_a) * inv_a0, 0.0, 1.0);
	NORMAL = n;
	EMISSION = refl.rgb;
	ALBEDO = lit_rgb * a0 * through / max(refl.a, 1e-4);
	ROUGHNESS = 0.85;
	SPECULAR = 0.25 * lit_w;
	METALLIC = 0.0;
	ALPHA = refl.a * (1.0 - clip_w);
#if defined(BREAKER_LIP)
	ALPHA *= lip_shown;
#endif
#endif
#endif // UNDERWATER_SURFACE
#if defined(RT)
	} // !IN_ANY_HIT (a fragment() cannot return)
#endif
}
#endif // UNDERWATER_FOG

#if !defined(RT) && !defined(UNDERWATER_SURFACE) && !defined(UNDERWATER_FOG)
// The lights on the water: foam and wet sand (ALBEDO) as a Lambert surface, and the open water's sun share
// (water_raster_reflections.h), all under each light's shadow and cloud projector.
void light() {
	// The sun through the waves' own crests (v_wave_through, fragment()); other lights as they come.
	float through = LIGHT_IS_DIRECTIONAL ? v_wave_through : 1.0;
	DIFFUSE_LIGHT += LIGHT_COLOR * ATTENUATION * through * max(dot(NORMAL, LIGHT), 0.0) / PI;
	SPECULAR_LIGHT += water_raster_sun_light(LIGHT, VIEW, LIGHT_COLOR * ATTENUATION, LIGHT_IS_DIRECTIONAL, INV_VIEW_MATRIX, wr_sun_body * through, wr_sun_glint, wr_sun_a2);
	if (LIGHT_IS_DIRECTIONAL && dot(wr_crest, vec3(1.0)) > 0.0) {
		// Crest glow: looking toward the sun (<L,-V>^4: VIEW points at the camera, LIGHT at the sun) through a
		// crest whose face turns from it ((0.5 - 0.5 L.N)^3). Not through v_wave_through: this light crossed the
		// crest on purpose.
		float toward = pow(max(dot(LIGHT, -VIEW), 0.0), 4.0);
		float back = 0.5 - 0.5 * dot(LIGHT, NORMAL);
		SPECULAR_LIGHT += LIGHT_COLOR * ATTENUATION * wr_crest * (toward * back * back * back);
	}
}
#endif
)";

// Cat's paws (docs/ideas/wind.md): the shared wind's gusts roughen the short waves where they pass. The short waves'
// mean square slope follows the local wind, linearly as Cox and Munk (1954) measured it (0.003 + 0.00512 U10),
// and nearly vanishes below the capillary onset (about 1 m/s: glassy patches in a lull). Their ratio to the mean
// wind's scales the detail band's slopes and the roughness it hands over at distance.
static String _water_wind_src() {
#ifdef MODULE_WEATHER_ENABLED
	// The gusts roughen the detail band, which the solver makes: without it the wind's four maps aren't declared.
	String c = "#ifndef WATER_NO_SOLVER\n" + WeatherMap3D::get_wind_shader_code();
	c += R"(
uniform bool cats_paws = true;
uniform bool weather_possible = true; // set by the node
float water_short_slope_var(float u10) {
	return 0.0005 + (0.0025 + 0.00512 * u10) * smoothstep(0.7, 2.5, u10);
}
// Short-wave slope variance against the mean wind's, at a point of the surface (1: no weather, or no gust).
float water_cats_paw(vec2 xz) {
	if (!cats_paws || !weather_possible || weather_map_rect.z <= 0.0) {
		return 1.0;
	}
	vec2 m10 = textureLod(weather_wind_map, (xz - weather_map_rect.xy) / weather_map_rect.zw, 0.0).rg;
	float z0 = max(weather_wind_info.w, 1e-5);
	vec3 w = weather_wind(vec3(xz.x, 0.0, xz.y), 2.0);
	float u_local = length(w.xz) / max(weather_open_profile(2.0, z0), 1e-3);
	return clamp(water_short_slope_var(u_local) / water_short_slope_var(length(m10)), 0.1, 4.0);
}
#endif
)";
	return c;
#else
	return R"(
uniform bool cats_paws = true;
float water_cats_paw(vec2 xz) {
	return 1.0;
}
)";
#endif
}

// The whole shader: head, the shared wind, the raster reflections (water_raster_reflections.h), tail.
static const String &water_shader_src() {
	static const String src = String(WATER_SHADER_SRC_HEAD) + BaseMaterial3D::get_rain_functions_code(true) + "\nuniform bool rain_rings = true;\nuniform bool rain_possible = true; // set by the node\n" + _water_wind_src() + WATER_RASTER_REFLECTIONS_GLSL + WATER_FOAM_SHARED_GLSL + WATER_SEDIMENT_GLSL + WATER_SHADER_SRC_TAIL;
	return src;
}

// The shader's feature variant (WATER_SHADER_SRC_HEAD's WF_ names): the defines for the features in p_features, or
// every feature when physics/physx_3d/water/shader_feature_variants is off.
static String water_variant_defines(uint32_t p_features) {
	if (!GLOBAL_GET_CACHED(bool, "physics/physx_3d/water/shader_feature_variants")) {
		return "#define WATER_ALL_FEATURES\n";
	}
	static const char *names[] = { "WATER_SHORE_WAVES", "WATER_DETAIL", "WATER_CONTACT_FOAM", "WATER_FLOW", "WATER_SHORE_GROUND", "WATER_VERTEX_NORMALS" };
	String d;
	for (int i = 0; i < 6; i++) {
		if (p_features & (1u << i)) {
			d += vformat("#define %s\n", names[i]);
		}
	}
	return d;
}

// Sign of the X/Z cross product of an up-facing PlaneMesh triangle -- measured
// from PlaneMesh itself rather than assumed from a winding convention.
real_t plane_mesh_xz_winding() {
	Ref<PlaneMesh> ref_plane;
	ref_plane.instantiate();
	const Vector<Face3> faces = ref_plane->get_faces();
	if (faces.is_empty()) {
		return 1.0;
	}
	const Face3 &f = faces[0];
	const Vector2 a(f.vertex[0].x, f.vertex[0].z), b(f.vertex[1].x, f.vertex[1].z), c(f.vertex[2].x, f.vertex[2].z);
	return (b - a).cross(c - a) < 0 ? -1.0 : 1.0;
}

// Inside or on the edge of triangle abc, either winding.
bool point_in_triangle(const Vector2 &p_p, const Vector2 &p_a, const Vector2 &p_b, const Vector2 &p_c) {
	const real_t d1 = (p_b - p_a).cross(p_p - p_a);
	const real_t d2 = (p_c - p_b).cross(p_p - p_b);
	const real_t d3 = (p_a - p_c).cross(p_p - p_c);
	const bool has_neg = d1 < 0 || d2 < 0 || d3 < 0;
	const bool has_pos = d1 > 0 || d2 > 0 || d3 > 0;
	return !(has_neg && has_pos);
}

// Liang-Barsky: does segment p0-p1 touch the box [p_min, p_max]?
bool segment_touches_box(const Vector2 &p_p0, const Vector2 &p_p1, const Vector2 &p_min, const Vector2 &p_max) {
	real_t t0 = 0.0, t1 = 1.0;
	const Vector2 d = p_p1 - p_p0;
	for (int axis = 0; axis < 2; axis++) {
		const real_t q0 = p_min[axis] - p_p0[axis];
		const real_t q1 = p_max[axis] - p_p0[axis];
		if (Math::abs(d[axis]) < (real_t)1e-12) {
			if (q0 > 0 || q1 < 0) {
				return false;
			}
			continue;
		}
		real_t ta = q0 / d[axis];
		real_t tb = q1 / d[axis];
		if (ta > tb) {
			SWAP(ta, tb);
		}
		t0 = MAX(t0, ta);
		t1 = MIN(t1, tb);
		if (t0 > t1) {
			return false;
		}
	}
	return true;
}

// Sutherland-Hodgman: clip a convex polygon to a counter-clockwise triangle.
void clip_to_triangle(LocalVector<Vector2> &r_poly, const Vector2 p_tri[3]) {
	LocalVector<Vector2> out;
	for (int e = 0; e < 3 && r_poly.size() >= 3; e++) {
		const Vector2 a = p_tri[e];
		const Vector2 edge = p_tri[(e + 1) % 3] - a;
		out.clear();
		for (uint32_t i = 0; i < r_poly.size(); i++) {
			const Vector2 cur = r_poly[i];
			const Vector2 prev = r_poly[(i + r_poly.size() - 1) % r_poly.size()];
			const real_t side_cur = edge.cross(cur - a);
			const real_t side_prev = edge.cross(prev - a);
			if (side_cur >= 0) {
				if (side_prev < 0) {
					out.push_back(prev + (cur - prev) * (side_prev / (side_prev - side_cur)));
				}
				out.push_back(cur);
			} else if (side_prev >= 0) {
				out.push_back(prev + (cur - prev) * (side_prev / (side_prev - side_cur)));
			}
		}
		r_poly = out;
	}
}

} // namespace

void PhysXWaterSurface3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_domain_size", "size"), &PhysXWaterSurface3D::set_domain_size);
	ClassDB::bind_method(D_METHOD("get_domain_size"), &PhysXWaterSurface3D::get_domain_size);
	ClassDB::bind_method(D_METHOD("set_grid_resolution", "n"), &PhysXWaterSurface3D::set_grid_resolution);
	ClassDB::bind_method(D_METHOD("get_grid_resolution"), &PhysXWaterSurface3D::get_grid_resolution);
	ClassDB::bind_method(D_METHOD("set_depth", "depth"), &PhysXWaterSurface3D::set_depth);
	ClassDB::bind_method(D_METHOD("get_depth"), &PhysXWaterSurface3D::get_depth);
	ClassDB::bind_method(D_METHOD("set_water_level", "level"), &PhysXWaterSurface3D::set_water_level);
	ClassDB::bind_method(D_METHOD("get_water_level"), &PhysXWaterSurface3D::get_water_level);
	ClassDB::bind_method(D_METHOD("set_tide_enabled", "enabled"), &PhysXWaterSurface3D::set_tide_enabled);
	ClassDB::bind_method(D_METHOD("get_tide_enabled"), &PhysXWaterSurface3D::get_tide_enabled);
	ClassDB::bind_method(D_METHOD("set_tide_amplitude", "constituent", "metres"), &PhysXWaterSurface3D::set_tide_amplitude);
	ClassDB::bind_method(D_METHOD("get_tide_amplitude", "constituent"), &PhysXWaterSurface3D::get_tide_amplitude);
	ClassDB::bind_method(D_METHOD("set_tide_phase", "constituent", "degrees"), &PhysXWaterSurface3D::set_tide_phase);
	ClassDB::bind_method(D_METHOD("get_tide_phase", "constituent"), &PhysXWaterSurface3D::get_tide_phase);
	ClassDB::bind_method(D_METHOD("get_tide_at_julian_day", "jd_ut"), &PhysXWaterSurface3D::get_tide_at_julian_day);
	ClassDB::bind_method(D_METHOD("get_tide_height"), &PhysXWaterSurface3D::get_tide_height);
	BIND_ENUM_CONSTANT(TIDE_M2);
	BIND_ENUM_CONSTANT(TIDE_S2);
	BIND_ENUM_CONSTANT(TIDE_N2);
	BIND_ENUM_CONSTANT(TIDE_K1);
	BIND_ENUM_CONSTANT(TIDE_O1);
	ClassDB::bind_method(D_METHOD("set_damping", "damping"), &PhysXWaterSurface3D::set_damping);
	ClassDB::bind_method(D_METHOD("get_damping"), &PhysXWaterSurface3D::get_damping);
	ClassDB::bind_method(D_METHOD("set_ripple_amplitude", "amplitude"), &PhysXWaterSurface3D::set_ripple_amplitude);
	ClassDB::bind_method(D_METHOD("get_ripple_amplitude"), &PhysXWaterSurface3D::get_ripple_amplitude);

	ClassDB::bind_method(D_METHOD("set_ocean_grid_resolution", "n"), &PhysXWaterSurface3D::set_ocean_grid_resolution);
	ClassDB::bind_method(D_METHOD("get_ocean_grid_resolution"), &PhysXWaterSurface3D::get_ocean_grid_resolution);
	ClassDB::bind_method(D_METHOD("set_ocean_domain_size", "size"), &PhysXWaterSurface3D::set_ocean_domain_size);
	ClassDB::bind_method(D_METHOD("get_ocean_domain_size"), &PhysXWaterSurface3D::get_ocean_domain_size);
	ClassDB::bind_method(D_METHOD("set_wind_speed", "speed"), &PhysXWaterSurface3D::set_wind_speed);
	ClassDB::bind_method(D_METHOD("get_wind_speed"), &PhysXWaterSurface3D::get_wind_speed);
	ClassDB::bind_method(D_METHOD("set_wind_direction", "dir"), &PhysXWaterSurface3D::set_wind_direction);
	ClassDB::bind_method(D_METHOD("get_wind_direction"), &PhysXWaterSurface3D::get_wind_direction);
	ClassDB::bind_method(D_METHOD("set_shore_waves", "enabled"), &PhysXWaterSurface3D::set_shore_waves);
	ClassDB::bind_method(D_METHOD("get_shore_waves"), &PhysXWaterSurface3D::get_shore_waves);
	ClassDB::bind_method(D_METHOD("set_shore_wave_height", "height"), &PhysXWaterSurface3D::set_shore_wave_height);
	ClassDB::bind_method(D_METHOD("get_shore_wave_height"), &PhysXWaterSurface3D::get_shore_wave_height);
	ClassDB::bind_method(D_METHOD("set_mesh_detail", "detail"), &PhysXWaterSurface3D::set_mesh_detail);
	ClassDB::bind_method(D_METHOD("get_mesh_detail"), &PhysXWaterSurface3D::get_mesh_detail);
	ClassDB::bind_method(D_METHOD("set_near_mesh_step", "step"), &PhysXWaterSurface3D::set_near_mesh_step);
	ClassDB::bind_method(D_METHOD("get_near_mesh_step"), &PhysXWaterSurface3D::get_near_mesh_step);
	ClassDB::bind_method(D_METHOD("set_shore_wave_curl", "curl"), &PhysXWaterSurface3D::set_shore_wave_curl);
	ClassDB::bind_method(D_METHOD("get_shore_wave_curl"), &PhysXWaterSurface3D::get_shore_wave_curl);
	ClassDB::bind_method(D_METHOD("set_shore_wave_groups", "groups"), &PhysXWaterSurface3D::set_shore_wave_groups);
	ClassDB::bind_method(D_METHOD("get_shore_wave_groups"), &PhysXWaterSurface3D::get_shore_wave_groups);
	ClassDB::bind_method(D_METHOD("set_shore_spray", "enabled"), &PhysXWaterSurface3D::set_shore_spray);
	ClassDB::bind_method(D_METHOD("get_shore_spray"), &PhysXWaterSurface3D::get_shore_spray);
	ClassDB::bind_method(D_METHOD("set_shore_spray_amount", "amount"), &PhysXWaterSurface3D::set_shore_spray_amount);
	ClassDB::bind_method(D_METHOD("get_shore_spray_amount"), &PhysXWaterSurface3D::get_shore_spray_amount);
	ClassDB::bind_method(D_METHOD("get_breaker_stats"), &PhysXWaterSurface3D::get_breaker_stats);
	ClassDB::bind_method(D_METHOD("set_wave_reflection", "coefficient"), &PhysXWaterSurface3D::set_wave_reflection);
	ClassDB::bind_method(D_METHOD("get_wave_reflection"), &PhysXWaterSurface3D::get_wave_reflection);
	ClassDB::bind_method(D_METHOD("set_wave_shelter", "enabled"), &PhysXWaterSurface3D::set_wave_shelter);
	ClassDB::bind_method(D_METHOD("get_wave_shelter"), &PhysXWaterSurface3D::get_wave_shelter);
	ClassDB::bind_method(D_METHOD("set_impact_spray", "enabled"), &PhysXWaterSurface3D::set_impact_spray);
	ClassDB::bind_method(D_METHOD("get_impact_spray"), &PhysXWaterSurface3D::get_impact_spray);
	ClassDB::bind_method(D_METHOD("set_impact_spray_amount", "amount"), &PhysXWaterSurface3D::set_impact_spray_amount);
	ClassDB::bind_method(D_METHOD("get_impact_spray_amount"), &PhysXWaterSurface3D::get_impact_spray_amount);
	ClassDB::bind_method(D_METHOD("get_impact_spray_rate"), &PhysXWaterSurface3D::get_impact_spray_rate);
	ClassDB::bind_method(D_METHOD("set_crest_spray", "enabled"), &PhysXWaterSurface3D::set_crest_spray);
	ClassDB::bind_method(D_METHOD("get_crest_spray"), &PhysXWaterSurface3D::get_crest_spray);
	ClassDB::bind_method(D_METHOD("set_crest_spray_amount", "amount"), &PhysXWaterSurface3D::set_crest_spray_amount);
	ClassDB::bind_method(D_METHOD("get_crest_spray_amount"), &PhysXWaterSurface3D::get_crest_spray_amount);
	ClassDB::bind_method(D_METHOD("get_crest_spray_rate"), &PhysXWaterSurface3D::get_crest_spray_rate);
	ClassDB::bind_method(D_METHOD("set_crest_sheets", "enabled"), &PhysXWaterSurface3D::set_crest_sheets);
	ClassDB::bind_method(D_METHOD("get_crest_sheets"), &PhysXWaterSurface3D::get_crest_sheets);
	ClassDB::bind_method(D_METHOD("set_crest_sheet_amount", "amount"), &PhysXWaterSurface3D::set_crest_sheet_amount);
	ClassDB::bind_method(D_METHOD("get_crest_sheet_amount"), &PhysXWaterSurface3D::get_crest_sheet_amount);
	ClassDB::bind_method(D_METHOD("get_crest_sheet_count"), &PhysXWaterSurface3D::get_crest_sheet_count);
	ClassDB::bind_method(D_METHOD("set_shore_wave_period", "period"), &PhysXWaterSurface3D::set_shore_wave_period);
	ClassDB::bind_method(D_METHOD("get_shore_wave_period"), &PhysXWaterSurface3D::get_shore_wave_period);
	ClassDB::bind_method(D_METHOD("set_shore_wave_direction", "direction"), &PhysXWaterSurface3D::set_shore_wave_direction);
	ClassDB::bind_method(D_METHOD("get_shore_wave_direction"), &PhysXWaterSurface3D::get_shore_wave_direction);
	ClassDB::bind_method(D_METHOD("set_wave_cascades", "count"), &PhysXWaterSurface3D::set_wave_cascades);
	ClassDB::bind_method(D_METHOD("get_wave_cascades"), &PhysXWaterSurface3D::get_wave_cascades);
	ClassDB::bind_method(D_METHOD("set_detail_waves", "enabled"), &PhysXWaterSurface3D::set_detail_waves);
	ClassDB::bind_method(D_METHOD("get_detail_waves"), &PhysXWaterSurface3D::get_detail_waves);
	ClassDB::bind_method(D_METHOD("get_detail_wave_tile"), &PhysXWaterSurface3D::get_detail_wave_tile);
	ClassDB::bind_method(D_METHOD("get_detail_slope_variance"), &PhysXWaterSurface3D::get_detail_slope_variance);
	ClassDB::bind_method(D_METHOD("set_wave_cascade_ratio", "ratio"), &PhysXWaterSurface3D::set_wave_cascade_ratio);
	ClassDB::bind_method(D_METHOD("get_wave_cascade_ratio"), &PhysXWaterSurface3D::get_wave_cascade_ratio);
	ClassDB::bind_method(D_METHOD("set_wave_tile_breakup", "enabled"), &PhysXWaterSurface3D::set_wave_tile_breakup);
	ClassDB::bind_method(D_METHOD("get_wave_tile_breakup"), &PhysXWaterSurface3D::get_wave_tile_breakup);
	ClassDB::bind_method(D_METHOD("get_wave_cascade_size", "index"), &PhysXWaterSurface3D::get_wave_cascade_size);
	ClassDB::bind_method(D_METHOD("set_wave_amplitude", "amplitude"), &PhysXWaterSurface3D::set_wave_amplitude);
	ClassDB::bind_method(D_METHOD("get_wave_amplitude"), &PhysXWaterSurface3D::get_wave_amplitude);
	ClassDB::bind_method(D_METHOD("set_cull_margin", "margin"), &PhysXWaterSurface3D::set_cull_margin);
	ClassDB::bind_method(D_METHOD("get_cull_margin"), &PhysXWaterSurface3D::get_cull_margin);
	ClassDB::bind_method(D_METHOD("set_fetch", "fetch"), &PhysXWaterSurface3D::set_fetch);
	ClassDB::bind_method(D_METHOD("get_fetch"), &PhysXWaterSurface3D::get_fetch);
	ClassDB::bind_method(D_METHOD("get_effective_fetch"), &PhysXWaterSurface3D::get_effective_fetch);
	ClassDB::bind_method(D_METHOD("set_current", "current"), &PhysXWaterSurface3D::set_current);
	ClassDB::bind_method(D_METHOD("get_current"), &PhysXWaterSurface3D::get_current);
	ClassDB::bind_method(D_METHOD("set_flow_period", "period"), &PhysXWaterSurface3D::set_flow_period);
	ClassDB::bind_method(D_METHOD("get_flow_period"), &PhysXWaterSurface3D::get_flow_period);
	ClassDB::bind_method(D_METHOD("sample_flow", "world_position"), &PhysXWaterSurface3D::sample_flow);
	ClassDB::bind_method(D_METHOD("get_flow_texture"), &PhysXWaterSurface3D::get_flow_texture);
	ClassDB::bind_method(D_METHOD("rebake_flow"), &PhysXWaterSurface3D::rebake_flow);
	ClassDB::bind_method(D_METHOD("set_live_flow", "enabled"), &PhysXWaterSurface3D::set_live_flow);
	ClassDB::bind_method(D_METHOD("is_live_flow"), &PhysXWaterSurface3D::is_live_flow);
	ClassDB::bind_method(D_METHOD("set_wall_friction", "friction"), &PhysXWaterSurface3D::set_wall_friction);
	ClassDB::bind_method(D_METHOD("get_wall_friction"), &PhysXWaterSurface3D::get_wall_friction);
	ClassDB::bind_method(D_METHOD("get_live_flow_texture"), &PhysXWaterSurface3D::get_live_flow_texture);
	ClassDB::bind_method(D_METHOD("set_flow_foam", "strength"), &PhysXWaterSurface3D::set_flow_foam);
	ClassDB::bind_method(D_METHOD("get_flow_foam"), &PhysXWaterSurface3D::get_flow_foam);
	ClassDB::bind_method(D_METHOD("set_flow_foam_persistence", "seconds"), &PhysXWaterSurface3D::set_flow_foam_persistence);
	ClassDB::bind_method(D_METHOD("get_flow_foam_persistence"), &PhysXWaterSurface3D::get_flow_foam_persistence);
	ClassDB::bind_method(D_METHOD("set_flow_foam_impact", "enabled"), &PhysXWaterSurface3D::set_flow_foam_impact);
	ClassDB::bind_method(D_METHOD("get_flow_foam_impact"), &PhysXWaterSurface3D::get_flow_foam_impact);
	ClassDB::bind_method(D_METHOD("set_live_advected_ripples", "enabled"), &PhysXWaterSurface3D::set_live_advected_ripples);
	ClassDB::bind_method(D_METHOD("get_live_advected_ripples"), &PhysXWaterSurface3D::get_live_advected_ripples);
	ClassDB::bind_method(D_METHOD("set_choppiness", "choppiness"), &PhysXWaterSurface3D::set_choppiness);
	ClassDB::bind_method(D_METHOD("get_choppiness"), &PhysXWaterSurface3D::get_choppiness);
	ClassDB::bind_method(D_METHOD("set_normal_mode", "mode"), &PhysXWaterSurface3D::set_normal_mode);
	ClassDB::bind_method(D_METHOD("get_normal_mode"), &PhysXWaterSurface3D::get_normal_mode);
	ClassDB::bind_method(D_METHOD("set_foam_enabled", "enabled"), &PhysXWaterSurface3D::set_foam_enabled);
	ClassDB::bind_method(D_METHOD("get_foam_enabled"), &PhysXWaterSurface3D::get_foam_enabled);
	ClassDB::bind_method(D_METHOD("get_sediment"), &PhysXWaterSurface3D::get_sediment);
	ClassDB::bind_method(D_METHOD("set_sediment", "kg_m3"), &PhysXWaterSurface3D::set_sediment);
	ClassDB::bind_method(D_METHOD("get_water_volume"), &PhysXWaterSurface3D::get_water_volume);
	ClassDB::bind_method(D_METHOD("add_sediment", "position", "mineral_kg_s", "ash_kg_s"), &PhysXWaterSurface3D::contract_water_add_sediment);
	ClassDB::bind_method(D_METHOD("set_foam_threshold", "threshold"), &PhysXWaterSurface3D::set_foam_threshold);
	ClassDB::bind_method(D_METHOD("get_foam_threshold"), &PhysXWaterSurface3D::get_foam_threshold);
	ClassDB::bind_method(D_METHOD("set_whitecap_auto", "enabled"), &PhysXWaterSurface3D::set_whitecap_auto);
	ClassDB::bind_method(D_METHOD("get_whitecap_auto"), &PhysXWaterSurface3D::get_whitecap_auto);
	ClassDB::bind_method(D_METHOD("set_whitecap_cover_scale", "scale"), &PhysXWaterSurface3D::set_whitecap_cover_scale);
	ClassDB::bind_method(D_METHOD("get_whitecap_cover_scale"), &PhysXWaterSurface3D::get_whitecap_cover_scale);
	ClassDB::bind_method(D_METHOD("get_whitecap_target_cover"), &PhysXWaterSurface3D::get_whitecap_target_cover);
	ClassDB::bind_method(D_METHOD("get_whitecap_cover"), &PhysXWaterSurface3D::get_whitecap_cover);
	ClassDB::bind_method(D_METHOD("get_effective_foam_threshold"), &PhysXWaterSurface3D::get_effective_foam_threshold);
	ClassDB::bind_method(D_METHOD("set_body_foam", "rate"), &PhysXWaterSurface3D::set_body_foam);
	ClassDB::bind_method(D_METHOD("get_body_foam"), &PhysXWaterSurface3D::get_body_foam);
	ClassDB::bind_method(D_METHOD("set_foam_persistence", "seconds"), &PhysXWaterSurface3D::set_foam_persistence);
	ClassDB::bind_method(D_METHOD("get_foam_persistence"), &PhysXWaterSurface3D::get_foam_persistence);
	ClassDB::bind_method(D_METHOD("set_shore_foam_band", "depth"), &PhysXWaterSurface3D::set_shore_foam_band);
	ClassDB::bind_method(D_METHOD("get_shore_foam_band"), &PhysXWaterSurface3D::get_shore_foam_band);
	ClassDB::bind_method(D_METHOD("set_contact_foam", "enabled"), &PhysXWaterSurface3D::set_contact_foam);
	ClassDB::bind_method(D_METHOD("get_contact_foam"), &PhysXWaterSurface3D::get_contact_foam);
	ClassDB::bind_method(D_METHOD("set_contact_foam_mask", "mask"), &PhysXWaterSurface3D::set_contact_foam_mask);
	ClassDB::bind_method(D_METHOD("get_contact_foam_mask"), &PhysXWaterSurface3D::get_contact_foam_mask);
	ClassDB::bind_method(D_METHOD("set_contact_foam_width", "width"), &PhysXWaterSurface3D::set_contact_foam_width);
	ClassDB::bind_method(D_METHOD("get_contact_foam_width"), &PhysXWaterSurface3D::get_contact_foam_width);
	ClassDB::bind_method(D_METHOD("set_contact_foam_strength", "strength"), &PhysXWaterSurface3D::set_contact_foam_strength);
	ClassDB::bind_method(D_METHOD("get_contact_foam_strength"), &PhysXWaterSurface3D::get_contact_foam_strength);
	ClassDB::bind_method(D_METHOD("set_contact_foam_depth", "depth"), &PhysXWaterSurface3D::set_contact_foam_depth);
	ClassDB::bind_method(D_METHOD("get_contact_foam_depth"), &PhysXWaterSurface3D::get_contact_foam_depth);
	ClassDB::bind_method(D_METHOD("set_contact_foam_extent", "extent"), &PhysXWaterSurface3D::set_contact_foam_extent);
	ClassDB::bind_method(D_METHOD("get_contact_foam_extent"), &PhysXWaterSurface3D::get_contact_foam_extent);
	ClassDB::bind_method(D_METHOD("remeasure_contact_foam"), &PhysXWaterSurface3D::remeasure_contact_foam);
	ClassDB::bind_method(D_METHOD("get_contact_foam_cells"), &PhysXWaterSurface3D::get_contact_foam_cells);
	ClassDB::bind_method(D_METHOD("get_contact_foam_rays"), &PhysXWaterSurface3D::get_contact_foam_rays);
	ClassDB::bind_method(D_METHOD("is_shader_ready"), &PhysXWaterSurface3D::is_shader_ready);
	ClassDB::bind_method(D_METHOD("is_contact_foam_ready"), &PhysXWaterSurface3D::is_contact_foam_ready);
	ClassDB::bind_method(D_METHOD("set_open_sea_beyond", "open"), &PhysXWaterSurface3D::set_open_sea_beyond);
	ClassDB::bind_method(D_METHOD("set_sea_state", "wind_speed", "wind_direction", "wave_amplitude", "fetch"), &PhysXWaterSurface3D::set_sea_state);
	ClassDB::bind_method(D_METHOD("set_follow_weather", "enabled"), &PhysXWaterSurface3D::set_follow_weather);
	ClassDB::bind_method(D_METHOD("get_follow_weather"), &PhysXWaterSurface3D::get_follow_weather);
	ClassDB::bind_method(D_METHOD("recenter", "world_position"), &PhysXWaterSurface3D::recenter);
	ClassDB::bind_method(D_METHOD("remeasure_seabed"), &PhysXWaterSurface3D::remeasure_seabed);
	ClassDB::bind_method(D_METHOD("get_open_sea_beyond"), &PhysXWaterSurface3D::get_open_sea_beyond);
	ClassDB::bind_method(D_METHOD("set_shore_undertow", "speed"), &PhysXWaterSurface3D::set_shore_undertow);
	ClassDB::bind_method(D_METHOD("get_shore_undertow"), &PhysXWaterSurface3D::get_shore_undertow);
	ClassDB::bind_method(D_METHOD("set_swash_run_up", "height"), &PhysXWaterSurface3D::set_swash_run_up);
	ClassDB::bind_method(D_METHOD("get_swash_run_up"), &PhysXWaterSurface3D::get_swash_run_up);
	ClassDB::bind_method(D_METHOD("set_swash_drain_speed", "speed"), &PhysXWaterSurface3D::set_swash_drain_speed);
	ClassDB::bind_method(D_METHOD("get_swash_drain_speed"), &PhysXWaterSurface3D::get_swash_drain_speed);
	ClassDB::bind_method(D_METHOD("set_wet_sand_dry_time", "seconds"), &PhysXWaterSurface3D::set_wet_sand_dry_time);
	ClassDB::bind_method(D_METHOD("get_wet_sand_dry_time"), &PhysXWaterSurface3D::get_wet_sand_dry_time);
	ClassDB::bind_method(D_METHOD("set_contact_wetness", "enabled"), &PhysXWaterSurface3D::set_contact_wetness);
	ClassDB::bind_method(D_METHOD("get_contact_wetness"), &PhysXWaterSurface3D::get_contact_wetness);

	ClassDB::bind_method(D_METHOD("set_surface_mesh", "mesh"), &PhysXWaterSurface3D::set_surface_mesh);
	ClassDB::bind_method(D_METHOD("get_surface_mesh"), &PhysXWaterSurface3D::get_surface_mesh);
	ClassDB::bind_method(D_METHOD("set_seabed_from_floor", "enabled"), &PhysXWaterSurface3D::set_seabed_from_floor);
	ClassDB::bind_method(D_METHOD("get_seabed_from_floor"), &PhysXWaterSurface3D::get_seabed_from_floor);
	ClassDB::bind_method(D_METHOD("set_seabed_collision_mask", "mask"), &PhysXWaterSurface3D::set_seabed_collision_mask);
	ClassDB::bind_method(D_METHOD("get_seabed_collision_mask"), &PhysXWaterSurface3D::get_seabed_collision_mask);
	ClassDB::bind_method(D_METHOD("set_seabed_probe_height", "height"), &PhysXWaterSurface3D::set_seabed_probe_height);
	ClassDB::bind_method(D_METHOD("get_seabed_probe_height"), &PhysXWaterSurface3D::get_seabed_probe_height);
	ClassDB::bind_method(D_METHOD("set_terrain_source", "path"), &PhysXWaterSurface3D::set_terrain_source);
	ClassDB::bind_method(D_METHOD("get_terrain_source"), &PhysXWaterSurface3D::get_terrain_source);
	ClassDB::bind_method(D_METHOD("_on_terrain_holes_changed", "rect"), &PhysXWaterSurface3D::_on_terrain_holes_changed);
	ClassDB::bind_method(D_METHOD("set_shallow_fade_depth", "depth"), &PhysXWaterSurface3D::set_shallow_fade_depth);
	ClassDB::bind_method(D_METHOD("get_shallow_fade_depth"), &PhysXWaterSurface3D::get_shallow_fade_depth);
	ClassDB::bind_method(D_METHOD("set_render_extent", "extent"), &PhysXWaterSurface3D::set_render_extent);
	ClassDB::bind_method(D_METHOD("get_render_extent"), &PhysXWaterSurface3D::get_render_extent);
	ClassDB::bind_method(D_METHOD("set_water_material", "material"), &PhysXWaterSurface3D::set_water_material);
	ClassDB::bind_method(D_METHOD("set_water_type", "type"), &PhysXWaterSurface3D::set_water_type);
	ClassDB::bind_method(D_METHOD("get_water_type"), &PhysXWaterSurface3D::get_water_type);
	ClassDB::bind_method(D_METHOD("get_water_sighting_range"), &PhysXWaterSurface3D::get_water_sighting_range);
	ClassDB::bind_method(D_METHOD("get_water_material"), &PhysXWaterSurface3D::get_water_material);

	ClassDB::bind_method(D_METHOD("set_raster_reflections", "enabled"), &PhysXWaterSurface3D::set_raster_reflections);
	ClassDB::bind_method(D_METHOD("get_raster_reflections"), &PhysXWaterSurface3D::get_raster_reflections);
	ClassDB::bind_method(D_METHOD("set_underwater_enabled", "enabled"), &PhysXWaterSurface3D::set_underwater_enabled);
	ClassDB::bind_method(D_METHOD("get_underwater_enabled"), &PhysXWaterSurface3D::get_underwater_enabled);
	ClassDB::bind_method(D_METHOD("set_underwater_meniscus", "strength"), &PhysXWaterSurface3D::set_underwater_meniscus);
	ClassDB::bind_method(D_METHOD("get_underwater_meniscus"), &PhysXWaterSurface3D::get_underwater_meniscus);
	ClassDB::bind_method(D_METHOD("set_underwater_caustic_shafts", "enabled"), &PhysXWaterSurface3D::set_underwater_caustic_shafts);
	ClassDB::bind_method(D_METHOD("get_underwater_caustic_shafts"), &PhysXWaterSurface3D::get_underwater_caustic_shafts);
	ClassDB::bind_method(D_METHOD("is_camera_underwater"), &PhysXWaterSurface3D::is_camera_underwater);
	ClassDB::bind_method(D_METHOD("set_caustics_enabled", "enabled"), &PhysXWaterSurface3D::set_caustics_enabled);
	ClassDB::bind_method(D_METHOD("get_caustics_enabled"), &PhysXWaterSurface3D::get_caustics_enabled);
	ClassDB::bind_method(D_METHOD("set_caustics_sun_direction", "direction"), &PhysXWaterSurface3D::set_caustics_sun_direction);
	ClassDB::bind_method(D_METHOD("get_caustics_sun_direction"), &PhysXWaterSurface3D::get_caustics_sun_direction);
	ClassDB::bind_method(D_METHOD("set_caustics_reference_depth", "depth"), &PhysXWaterSurface3D::set_caustics_reference_depth);
	ClassDB::bind_method(D_METHOD("get_caustics_reference_depth"), &PhysXWaterSurface3D::get_caustics_reference_depth);
	ClassDB::bind_method(D_METHOD("set_reflected_light_enabled", "enabled"), &PhysXWaterSurface3D::set_reflected_light_enabled);
	ClassDB::bind_method(D_METHOD("is_reflected_light_enabled"), &PhysXWaterSurface3D::is_reflected_light_enabled);
	ClassDB::bind_method(D_METHOD("set_reflected_light_energy", "energy"), &PhysXWaterSurface3D::set_reflected_light_energy);
	ClassDB::bind_method(D_METHOD("get_reflected_light_energy"), &PhysXWaterSurface3D::get_reflected_light_energy);
	ClassDB::bind_method(D_METHOD("set_foam_shade", "shade"), &PhysXWaterSurface3D::set_foam_shade);
	ClassDB::bind_method(D_METHOD("get_foam_shade"), &PhysXWaterSurface3D::get_foam_shade);
	ClassDB::bind_method(D_METHOD("get_caustics_texture"), &PhysXWaterSurface3D::get_caustics_texture);
	ClassDB::bind_method(D_METHOD("get_caustics_light_right"), &PhysXWaterSurface3D::get_caustics_light_right);
	ClassDB::bind_method(D_METHOD("get_caustics_light_up"), &PhysXWaterSurface3D::get_caustics_light_up);
	ClassDB::bind_method(D_METHOD("get_caustics_origin"), &PhysXWaterSurface3D::get_caustics_origin);
	ClassDB::bind_method(D_METHOD("get_caustics_half_extent"), &PhysXWaterSurface3D::get_caustics_half_extent);
	ClassDB::bind_method(D_METHOD("get_caustics_tile_size"), &PhysXWaterSurface3D::get_caustics_tile_size);

	ClassDB::bind_method(D_METHOD("sample_height", "world_pos"), &PhysXWaterSurface3D::sample_height);
	ClassDB::bind_method(D_METHOD("sample_height_excluding_wake", "world_pos", "wake"), &PhysXWaterSurface3D::_sample_height_excluding_wake_bind);
	ClassDB::bind_method(D_METHOD("sample_vertical_speed", "world_pos"), &PhysXWaterSurface3D::sample_vertical_speed);
	ClassDB::bind_method(D_METHOD("is_wet", "world_pos"), &PhysXWaterSurface3D::is_wet);
	ClassDB::bind_method(D_METHOD("sample_depth", "world_pos"), &PhysXWaterSurface3D::sample_depth);
	ClassDB::bind_method(D_METHOD("sample_swash", "world_pos"), &PhysXWaterSurface3D::sample_swash);
	ClassDB::bind_method(D_METHOD("submit_sphere", "owner", "world_pos", "radius", "strength"), &PhysXWaterSurface3D::submit_sphere, DEFVAL(1.0f));
	ClassDB::bind_method(D_METHOD("clear_sphere", "owner"), &PhysXWaterSurface3D::clear_sphere);
	ClassDB::bind_method(D_METHOD("submit_impulse", "world_pos", "radius", "strength"), &PhysXWaterSurface3D::submit_impulse);
	ClassDB::bind_method(D_METHOD("submit_wave", "world_pos", "direction", "height", "period", "width"), &PhysXWaterSurface3D::submit_wave);
	ClassDB::bind_method(D_METHOD("set_inflow", "owner", "at", "direction", "width", "discharge"), &PhysXWaterSurface3D::set_inflow);
	ClassDB::bind_method(D_METHOD("clear_inflow", "owner"), &PhysXWaterSurface3D::clear_inflow);
	ClassDB::bind_method(D_METHOD("set_outflow", "owner", "at", "direction", "width", "crest", "coefficient"), &PhysXWaterSurface3D::set_outflow);
	ClassDB::bind_method(D_METHOD("clear_outflow", "owner"), &PhysXWaterSurface3D::clear_outflow);
	ClassDB::bind_static_method("PhysXWaterSurface3D", D_METHOD("weir_discharge", "coefficient", "width", "head"), &PhysXWaterSurface3D::weir_discharge);
	ClassDB::bind_method(D_METHOD("set_level_from_flows", "enabled"), &PhysXWaterSurface3D::set_level_from_flows);
	ClassDB::bind_method(D_METHOD("get_level_from_flows"), &PhysXWaterSurface3D::get_level_from_flows);
	ClassDB::bind_method(D_METHOD("set_catchment_inflow", "discharge"), &PhysXWaterSurface3D::set_catchment_inflow);
	ClassDB::bind_method(D_METHOD("get_catchment_inflow"), &PhysXWaterSurface3D::get_catchment_inflow);
	ClassDB::bind_method(D_METHOD("get_rain_inflow"), &PhysXWaterSurface3D::get_rain_inflow);
	ClassDB::bind_method(D_METHOD("set_flood_peak_ratio", "ratio"), &PhysXWaterSurface3D::set_flood_peak_ratio);
	ClassDB::bind_method(D_METHOD("get_flood_peak_ratio"), &PhysXWaterSurface3D::get_flood_peak_ratio);
	ClassDB::bind_method(D_METHOD("set_flood_peak_day", "day"), &PhysXWaterSurface3D::set_flood_peak_day);
	ClassDB::bind_method(D_METHOD("get_flood_peak_day"), &PhysXWaterSurface3D::get_flood_peak_day);
	ClassDB::bind_method(D_METHOD("get_high_water_at", "world_position"), &PhysXWaterSurface3D::get_high_water_at);
	ClassDB::bind_method(D_METHOD("set_storm_wave_ratio", "ratio"), &PhysXWaterSurface3D::set_storm_wave_ratio);
	ClassDB::bind_method(D_METHOD("get_storm_wave_ratio"), &PhysXWaterSurface3D::get_storm_wave_ratio);
	ClassDB::bind_method(D_METHOD("set_storm_day", "day"), &PhysXWaterSurface3D::set_storm_day);
	ClassDB::bind_method(D_METHOD("get_storm_day"), &PhysXWaterSurface3D::get_storm_day);
	ClassDB::bind_static_method("PhysXWaterSurface3D", D_METHOD("wave_runup", "height", "period", "slope"), &PhysXWaterSurface3D::wave_runup);
	ClassDB::bind_method(D_METHOD("get_outflow_discharge"), &PhysXWaterSurface3D::get_outflow_discharge);

	BIND_ENUM_CONSTANT(NORMAL_MODE_PER_PIXEL);
	BIND_ENUM_CONSTANT(NORMAL_MODE_PER_VERTEX);
	BIND_ENUM_CONSTANT(WAVE_SPREADING_COS2);
	BIND_ENUM_CONSTANT(WAVE_SPREADING_DONELAN_BANNER);
	BIND_ENUM_CONSTANT(WAVE_SPREADING_HASSELMANN);
	ClassDB::bind_method(D_METHOD("set_wave_spreading", "spreading"), &PhysXWaterSurface3D::set_wave_spreading);
	ClassDB::bind_method(D_METHOD("get_wave_spreading"), &PhysXWaterSurface3D::get_wave_spreading);
	ClassDB::bind_method(D_METHOD("set_swell_height", "height"), &PhysXWaterSurface3D::set_swell_height);
	ClassDB::bind_method(D_METHOD("get_swell_height"), &PhysXWaterSurface3D::get_swell_height);
	ClassDB::bind_method(D_METHOD("set_swell_period", "period"), &PhysXWaterSurface3D::set_swell_period);
	ClassDB::bind_method(D_METHOD("get_swell_period"), &PhysXWaterSurface3D::get_swell_period);
	ClassDB::bind_method(D_METHOD("set_swell_direction", "direction"), &PhysXWaterSurface3D::set_swell_direction);
	ClassDB::bind_method(D_METHOD("get_swell_direction"), &PhysXWaterSurface3D::get_swell_direction);
	ClassDB::bind_method(D_METHOD("set_swell", "swell"), &PhysXWaterSurface3D::set_swell);
	ClassDB::bind_method(D_METHOD("get_swell"), &PhysXWaterSurface3D::get_swell);

	ClassDB::bind_method(D_METHOD("set_step_mode", "mode"), &PhysXWaterSurface3D::set_step_mode);
	ClassDB::bind_method(D_METHOD("get_step_mode"), &PhysXWaterSurface3D::get_step_mode);
	ClassDB::bind_method(D_METHOD("set_ripple_rest_threshold", "threshold"), &PhysXWaterSurface3D::set_ripple_rest_threshold);
	ClassDB::bind_method(D_METHOD("get_ripple_rest_threshold"), &PhysXWaterSurface3D::get_ripple_rest_threshold);
	ClassDB::bind_method(D_METHOD("is_ripple_resting"), &PhysXWaterSurface3D::is_ripple_resting);
	ClassDB::bind_method(D_METHOD("is_resting"), &PhysXWaterSurface3D::is_resting);
	ClassDB::bind_method(D_METHOD("get_awake_reason"), &PhysXWaterSurface3D::get_awake_reason);
	BIND_ENUM_CONSTANT(STEP_MODE_PER_TICK);
	BIND_ENUM_CONSTANT(STEP_MODE_PER_FRAME);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "surface_mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"), "set_surface_mesh", "get_surface_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "domain_size"), "set_domain_size", "get_domain_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "grid_resolution"), "set_grid_resolution", "get_grid_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "depth"), "set_depth", "get_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "water_level"), "set_water_level", "get_water_level");
	ADD_GROUP("Tide", "tide_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "tide_enabled"), "set_tide_enabled", "get_tide_enabled");
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_m2_amplitude", PROPERTY_HINT_RANGE, "0,8,0.001,or_greater,suffix:m"), "set_tide_amplitude", "get_tide_amplitude", TIDE_M2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_m2_phase", PROPERTY_HINT_RANGE, "0,360,0.1,suffix:°"), "set_tide_phase", "get_tide_phase", TIDE_M2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_s2_amplitude", PROPERTY_HINT_RANGE, "0,8,0.001,or_greater,suffix:m"), "set_tide_amplitude", "get_tide_amplitude", TIDE_S2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_s2_phase", PROPERTY_HINT_RANGE, "0,360,0.1,suffix:°"), "set_tide_phase", "get_tide_phase", TIDE_S2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_n2_amplitude", PROPERTY_HINT_RANGE, "0,8,0.001,or_greater,suffix:m"), "set_tide_amplitude", "get_tide_amplitude", TIDE_N2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_n2_phase", PROPERTY_HINT_RANGE, "0,360,0.1,suffix:°"), "set_tide_phase", "get_tide_phase", TIDE_N2);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_k1_amplitude", PROPERTY_HINT_RANGE, "0,8,0.001,or_greater,suffix:m"), "set_tide_amplitude", "get_tide_amplitude", TIDE_K1);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_k1_phase", PROPERTY_HINT_RANGE, "0,360,0.1,suffix:°"), "set_tide_phase", "get_tide_phase", TIDE_K1);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_o1_amplitude", PROPERTY_HINT_RANGE, "0,8,0.001,or_greater,suffix:m"), "set_tide_amplitude", "get_tide_amplitude", TIDE_O1);
	ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "tide_o1_phase", PROPERTY_HINT_RANGE, "0,360,0.1,suffix:°"), "set_tide_phase", "get_tide_phase", TIDE_O1);
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "level_from_flows"), "set_level_from_flows", "get_level_from_flows");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "catchment_inflow", PROPERTY_HINT_RANGE, "0,50,0.01,or_greater,suffix:m³/s"), "set_catchment_inflow", "get_catchment_inflow");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flood_peak_ratio", PROPERTY_HINT_RANGE, "1,50,0.1,or_greater"), "set_flood_peak_ratio", "get_flood_peak_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "flood_peak_day", PROPERTY_HINT_RANGE, "0,364,1"), "set_flood_peak_day", "get_flood_peak_day");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "storm_wave_ratio", PROPERTY_HINT_RANGE, "1,10,0.1,or_greater"), "set_storm_wave_ratio", "get_storm_wave_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "storm_day", PROPERTY_HINT_RANGE, "0,364,1"), "set_storm_day", "get_storm_day");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping"), "set_damping", "get_damping");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ripple_amplitude", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_ripple_amplitude", "get_ripple_amplitude");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "step_mode", PROPERTY_HINT_ENUM, "Per Tick,Per Frame"), "set_step_mode", "get_step_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ripple_rest_threshold", PROPERTY_HINT_RANGE, "0,0.05,0.0001,or_greater,suffix:m"), "set_ripple_rest_threshold", "get_ripple_rest_threshold");

	ADD_GROUP("Shore waves", "shore_wave");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shore_waves"), "set_shore_waves", "get_shore_waves");
	// Deprecated: aliases of swell_height (as an rms height) and swell_period, kept for old scenes, not saved.
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_wave_height", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:m", PROPERTY_USAGE_NONE), "set_shore_wave_height", "get_shore_wave_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_wave_period", PROPERTY_HINT_RANGE, "1,30,0.1,suffix:s", PROPERTY_USAGE_NONE), "set_shore_wave_period", "get_shore_wave_period");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_wave_curl", PROPERTY_HINT_RANGE, "0,1.5,0.01"), "set_shore_wave_curl", "get_shore_wave_curl");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_wave_groups", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_shore_wave_groups", "get_shore_wave_groups");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shore_spray"), "set_shore_spray", "get_shore_spray");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shore_spray_amount", PROPERTY_HINT_RANGE, "16,65536,1"), "set_shore_spray_amount", "get_shore_spray_amount");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "shore_wave_direction"), "set_shore_wave_direction", "get_shore_wave_direction");
	ADD_GROUP("Seabed", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seabed_from_floor"), "set_seabed_from_floor", "get_seabed_from_floor");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seabed_collision_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_seabed_collision_mask", "get_seabed_collision_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "seabed_probe_height", PROPERTY_HINT_RANGE, "0.01,1000,0.01,or_greater,suffix:m"), "set_seabed_probe_height", "get_seabed_probe_height");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "terrain_source"), "set_terrain_source", "get_terrain_source");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shallow_fade_depth", PROPERTY_HINT_RANGE, "0.01,10,0.01,or_greater,suffix:m"), "set_shallow_fade_depth", "get_shallow_fade_depth");

	ADD_GROUP("Ocean", "ocean_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ocean_grid_resolution"), "set_ocean_grid_resolution", "get_ocean_grid_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mesh_detail", PROPERTY_HINT_RANGE, "1,4,1"), "set_mesh_detail", "get_mesh_detail");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "near_mesh_step", PROPERTY_HINT_RANGE, "0,1,0.005,suffix:m"), "set_near_mesh_step", "get_near_mesh_step");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "ocean_domain_size"), "set_ocean_domain_size", "get_ocean_domain_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wind_speed"), "set_wind_speed", "get_wind_speed");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "wind_direction"), "set_wind_direction", "get_wind_direction");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "follow_weather"), "set_follow_weather", "get_follow_weather");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wave_amplitude"), "set_wave_amplitude", "get_wave_amplitude");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "wave_cascades", PROPERTY_HINT_RANGE, "1,4,1"), "set_wave_cascades", "get_wave_cascades");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wave_cascade_ratio", PROPERTY_HINT_RANGE, "2,16,0.1"), "set_wave_cascade_ratio", "get_wave_cascade_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wave_tile_breakup"), "set_wave_tile_breakup", "get_wave_tile_breakup");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "detail_waves"), "set_detail_waves", "get_detail_waves");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fetch", PROPERTY_HINT_RANGE, "0,100000,1,or_greater,suffix:m"), "set_fetch", "get_fetch");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "wave_spreading", PROPERTY_HINT_ENUM, "Cos2,Donelan-Banner,Hasselmann"), "set_wave_spreading", "get_wave_spreading");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swell", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_swell", "get_swell");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swell_height", PROPERTY_HINT_RANGE, "0,8,0.05,or_greater,suffix:m"), "set_swell_height", "get_swell_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swell_period", PROPERTY_HINT_RANGE, "4,25,0.1,suffix:s"), "set_swell_period", "get_swell_period");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "swell_direction"), "set_swell_direction", "get_swell_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "choppiness", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_choppiness", "get_choppiness");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "foam_enabled"), "set_foam_enabled", "get_foam_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_threshold", PROPERTY_HINT_RANGE, "0,1.5,0.01"), "set_foam_threshold", "get_foam_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "whitecap_auto"), "set_whitecap_auto", "get_whitecap_auto");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "whitecap_cover_scale", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_whitecap_cover_scale", "get_whitecap_cover_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wave_reflection", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_wave_reflection", "get_wave_reflection");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wave_shelter"), "set_wave_shelter", "get_wave_shelter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "impact_spray"), "set_impact_spray", "get_impact_spray");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "impact_spray_amount", PROPERTY_HINT_RANGE, "16,50000,1,or_greater"), "set_impact_spray_amount", "get_impact_spray_amount");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "crest_spray"), "set_crest_spray", "get_crest_spray");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "crest_spray_amount", PROPERTY_HINT_RANGE, "16,65536,1"), "set_crest_spray_amount", "get_crest_spray_amount");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "crest_sheets"), "set_crest_sheets", "get_crest_sheets");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "crest_sheet_amount", PROPERTY_HINT_RANGE, "1,256,1"), "set_crest_sheet_amount", "get_crest_sheet_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_foam_band", PROPERTY_HINT_RANGE, "0,5,0.05,or_greater,suffix:m"), "set_shore_foam_band", "get_shore_foam_band");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "contact_foam"), "set_contact_foam", "get_contact_foam");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "contact_foam_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_contact_foam_mask", "get_contact_foam_mask");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "contact_foam_width", PROPERTY_HINT_RANGE, "0,6,0.05,or_greater,suffix:m"), "set_contact_foam_width", "get_contact_foam_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "contact_foam_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_contact_foam_strength", "get_contact_foam_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "contact_foam_depth", PROPERTY_HINT_RANGE, "0,3,0.05,or_greater,suffix:m"), "set_contact_foam_depth", "get_contact_foam_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "contact_foam_extent", PROPERTY_HINT_RANGE, "16,512,1,or_greater,suffix:m"), "set_contact_foam_extent", "get_contact_foam_extent");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "open_sea_beyond"), "set_open_sea_beyond", "get_open_sea_beyond");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_undertow", PROPERTY_HINT_RANGE, "0,1.5,0.01,or_greater,suffix:m/s"), "set_shore_undertow", "get_shore_undertow");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_persistence", PROPERTY_HINT_RANGE, "0.05,20,0.05,or_greater,suffix:s"), "set_foam_persistence", "get_foam_persistence");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "body_foam", PROPERTY_HINT_RANGE, "0,4,0.05,or_greater"), "set_body_foam", "get_body_foam");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swash_run_up", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater,suffix:m"), "set_swash_run_up", "get_swash_run_up");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "swash_drain_speed", PROPERTY_HINT_RANGE, "0.01,1,0.01,or_greater,suffix:m/s"), "set_swash_drain_speed", "get_swash_drain_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wet_sand_dry_time", PROPERTY_HINT_RANGE, "0.1,60,0.1,or_greater,suffix:s"), "set_wet_sand_dry_time", "get_wet_sand_dry_time");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "contact_wetness"), "set_contact_wetness", "get_contact_wetness");

	ADD_GROUP("Flow", "");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "current", PROPERTY_HINT_NONE, "suffix:m/s"), "set_current", "get_current");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flow_period", PROPERTY_HINT_RANGE, "0.25,10,0.05,or_greater,suffix:s"), "set_flow_period", "get_flow_period");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "live_flow"), "set_live_flow", "is_live_flow");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wall_friction", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater,suffix:1/s"), "set_wall_friction", "get_wall_friction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flow_foam", PROPERTY_HINT_RANGE, "0,4,0.05,or_greater"), "set_flow_foam", "get_flow_foam");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "flow_foam_persistence", PROPERTY_HINT_RANGE, "0.1,30,0.1,or_greater,suffix:s"), "set_flow_foam_persistence", "get_flow_foam_persistence");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "flow_foam_impact"), "set_flow_foam_impact", "get_flow_foam_impact");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "live_advected_ripples"), "set_live_advected_ripples", "get_live_advected_ripples");

	ADD_GROUP("Rendering", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "render_extent", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:m"), "set_render_extent", "get_render_extent");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cull_margin", PROPERTY_HINT_RANGE, "0,500,0.1,or_greater,suffix:m"), "set_cull_margin", "get_cull_margin");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "normal_mode", PROPERTY_HINT_ENUM, "Per Pixel,Per Vertex"), "set_normal_mode", "get_normal_mode");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "water_material", PROPERTY_HINT_RESOURCE_TYPE, "ShaderMaterial"), "set_water_material", "get_water_material");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "water_type", PROPERTY_HINT_ENUM, WaterTypes::hint()), "set_water_type", "get_water_type");

	ADD_GROUP("Underwater", "underwater_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "raster_reflections"), "set_raster_reflections", "get_raster_reflections");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "underwater_enabled"), "set_underwater_enabled", "get_underwater_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "underwater_meniscus", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_underwater_meniscus", "get_underwater_meniscus");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "underwater_caustic_shafts"), "set_underwater_caustic_shafts", "get_underwater_caustic_shafts");

	ADD_GROUP("Caustics", "caustic");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "caustics_enabled"), "set_caustics_enabled", "get_caustics_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "caustics_sun_direction"), "set_caustics_sun_direction", "get_caustics_sun_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "caustics_reference_depth", PROPERTY_HINT_RANGE, "0.1,50,0.1,or_greater"), "set_caustics_reference_depth", "get_caustics_reference_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "foam_shade", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_foam_shade", "get_foam_shade");

	ADD_GROUP("Reflected Light", "reflected_light_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "reflected_light_enabled"), "set_reflected_light_enabled", "is_reflected_light_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reflected_light_energy", PROPERTY_HINT_RANGE, "0,8,0.01,or_greater"), "set_reflected_light_energy", "get_reflected_light_energy");
}

void PhysXWaterSurface3D::set_step_mode(StepMode p_mode) {
	if (p_mode == step_mode) {
		return;
	}
	step_mode = p_mode;
	if (step_mode == STEP_MODE_PER_TICK && solver.has_queued_ticks()) {
		_frame_update(); // the ticks recorded so far still run
	}
	awake_reason = "off"; // _frame_update() decides from here on
}

void PhysXWaterSurface3D::set_ripple_rest_threshold(float p_threshold) {
	ripple_rest_threshold = MAX(p_threshold, 0.0f);
	solver.set_rest_threshold(ripple_rest_threshold);
}

void PhysXWaterSurface3D::set_domain_size(Vector2 p_size) {
	domain_size = p_size;
	_rebuild();
}

void PhysXWaterSurface3D::set_grid_resolution(int p_n) {
	grid_resolution = MAX(p_n, 4);
	_rebuild();
}

void PhysXWaterSurface3D::set_depth(float p_depth) {
	depth = MAX(p_depth, 0.1f);
	_rebuild();
}

void PhysXWaterSurface3D::set_water_level(float p_level) {
	water_level = p_level;
	_rebuild();
}

void PhysXWaterSurface3D::set_damping(float p_damping) {
	damping = p_damping;
	_rebuild();
}

void PhysXWaterSurface3D::set_ripple_amplitude(float p_amplitude) {
	ripple_amplitude = MAX(p_amplitude, 0.0f);
	_rebuild();
}

void PhysXWaterSurface3D::set_ocean_grid_resolution(int p_n) {
	// Must stay a power of two -- the Stockham FFT passes require it (see
	// water_solver.h). Round up rather than silently misbehave.
	int n = MAX(p_n, 4);
	int pow2 = 4;
	while (pow2 < n) {
		pow2 <<= 1;
	}
	ocean_grid_resolution = pow2;
	_rebuild();
}

void PhysXWaterSurface3D::set_ocean_domain_size(Vector2 p_size) {
	ocean_domain_size = p_size;
	_rebuild();
}

void PhysXWaterSurface3D::set_wind_speed(float p_speed) {
	wind_speed = MAX(p_speed, 0.01f);
	wind_explicit = true; // a hand-set wind wins over the weather's until follow_weather is set again
	_reinit_spectrum();
}

void PhysXWaterSurface3D::set_wind_direction(Vector2 p_dir) {
	wind_direction = p_dir;
	wind_explicit = true;
	_reinit_spectrum();
}

void PhysXWaterSurface3D::set_wave_amplitude(float p_amp) {
	wave_amplitude = MAX(p_amp, 0.0f);
	_reinit_spectrum();
}

void PhysXWaterSurface3D::set_wave_cascades(int p_count) {
	wave_cascades = CLAMP(p_count, 1, MAX_WAVE_CASCADES);
	_rebuild();
}

void PhysXWaterSurface3D::set_wave_cascade_ratio(float p_ratio) {
	wave_cascade_ratio = CLAMP(p_ratio, 2.0f, 16.0f);
	_rebuild();
}

// Tiles whose sides are whole multiples of each other repeat together: with a ratio of 6 the 40 m and 240 m tiles sum
// to a pattern that repeats exactly every 240 m, and the 5 m detail tile (an eighth of 40 m) lines up with cascade 0
// every 40 m, so the same chop, glints and whitecaps come back on a grid. Detuned, each tile is a little larger than
// the ratio asks, by a factor that leaves the ratio between neighbours as far from any simple fraction as can be
// (a fractional part of 0.382, 1 / phi^2, whose continued fraction is all ones after its first term): no two tiles
// line up again within kilometres (Tessendorf, "Simulating Ocean Water", 2001, on choosing patch sizes; the Godot
// FFT ocean by 2Retr0 picks unrelated cascade sizes for the same reason). Only grows a tile, so every tile still
// keeps its band's waves shorter than a quarter of its side.
static constexpr float WAVE_TILE_GOLDEN_FRACTION = 0.381966f;

Vector2 PhysXWaterSurface3D::get_wave_cascade_size(int p_index) const {
	const float i = (float)CLAMP(p_index, 0, MAX_WAVE_CASCADES - 1);
	// The ratio between neighbours grows by 0.382 (6 -> 6.382).
	const float ratio = wave_tile_breakup ? wave_cascade_ratio + WAVE_TILE_GOLDEN_FRACTION : wave_cascade_ratio;
	return ocean_domain_size * Math::pow(ratio, i);
}

void PhysXWaterSurface3D::set_wave_tile_breakup(bool p_enabled) {
	wave_tile_breakup = p_enabled;
	_rebuild();
}

// Cascade i keeps the waves shorter than a quarter of its tile; longer ones go to
// the next, larger tile (whose own Nyquist limit, pi N / (ratio L), stays above
// that for N >= 32 at ratio <= 8), so no tile shows its few longest, tiling waves.
float PhysXWaterSurface3D::_cascade_split(int p_index) const {
	const Vector2 size = get_wave_cascade_size(p_index);
	return 4.0f * Math::TAU / MIN(size.x, size.y);
}

void PhysXWaterSurface3D::_clear_cascades() {
	for (WaveCascade *c : extra_cascades) {
		memdelete(c);
	}
	extra_cascades.clear();
	if (detail_cascade != nullptr) {
		memdelete(detail_cascade);
		detail_cascade = nullptr;
	}
}

// The wind sea's rms height (m): the deep-water JONSWAP S(w) of water_spectrum_init.glsl integrated over the
// wavenumbers k_lo..k_hi, times wave_amplitude (which scales the variance by its square).
float PhysXWaterSurface3D::_wind_sea_sigma(float p_k_lo, float p_k_hi) const {
	const float g = 9.81f;
	const float u = MAX(wind_speed, 0.5f);
	const float fetch_m = MAX(get_effective_fetch(), 1.0f);
	const float a_j = 0.076f * Math::pow(u * u / (fetch_m * g), 0.22f);
	const float wp = 22.0f * Math::pow(g * g / (u * fetch_m), 1.0f / 3.0f);
	const float w0 = Math::sqrt(g * MAX(p_k_lo, 1e-4f));
	const float w1 = Math::sqrt(g * MAX(p_k_hi, MAX(p_k_lo, 1e-4f) * 1.001f));
	// Even steps in log w: the peak and the long tail both get their share.
	const int steps = 256;
	const float lw0 = Math::log(w0);
	const float dlw = (Math::log(w1) - lw0) / steps;
	double sum = 0.0;
	for (int j = 0; j < steps; j++) {
		const float w = Math::exp(lw0 + (j + 0.5f) * dlw);
		const float sg = w <= wp ? 0.07f : 0.09f;
		const float r = Math::exp(-(w - wp) * (w - wp) / (2.0f * sg * sg * wp * wp));
		const float s_w = a_j * g * g / Math::pow(w, 5.0f) * Math::exp(-1.25f * Math::pow(wp / w, 4.0f)) * Math::pow(3.3f, r);
		sum += s_w * w * dlw;
	}
	return Math::sqrt((float)sum) * wave_amplitude;
}

// The waves that reach the shore (m, rms train height). One swell describes the sea: swell_height is its
// significant height H_s, and the shore trains carry rms heights, H_rms = H_s / sqrt(2) for Rayleigh-distributed
// waves (Longuet-Higgins 1952). Open sea: that swell and the local wind sea reach the beach together; independent
// trains add by variance (H_rms^2 sums), and the wind follows the weather (follow_weather), so an onshore gale
// raises the surf as well as the open sea's chop (one weather system). Enclosed water (a surface_mesh outline) has
// no swell from outside: its shore waves are its own wind sea, and a still pond gets none.
float PhysXWaterSurface3D::_wind_sea_sigma_full() const {
	const Vector3 key(wind_speed, wave_amplitude, get_effective_fetch());
	breaking_sigma_lock.lock();
	if (key == breaking_sigma_key) {
		const float v = breaking_sigma;
		breaking_sigma_lock.unlock();
		return v;
	}
	breaking_sigma_lock.unlock();
	const float v = _wind_sea_sigma(0.001f, 100.0f);
	breaking_sigma_lock.lock();
	breaking_sigma_key = key;
	breaking_sigma = v;
	breaking_sigma_lock.unlock();
	return v;
}

float PhysXWaterSurface3D::_shore_height() const {
	const float hw = _shore_wind_sea_height();
	if (surface_mesh.is_null()) {
		const float hs = swell_height / Math::SQRT2;
		return Math::sqrt(hs * hs + hw * hw);
	}
	return hw;
}

// The local wind sea's rms height (m) for the shore trains: the ocean's own JONSWAP spectrum (H_rms = 2 sqrt(2)
// sigma), held to a fully developed sea (Pierson and Moskowitz 1964: H_s = 0.21 U^2 / g, so H_rms = H_s / sqrt(2)),
// since JONSWAP's fetch law (Hasselmann et al. 1973) holds only while the sea is still growing.
float PhysXWaterSurface3D::_shore_wind_sea_height() const {
	const float u = MAX(wind_speed, 0.5f);
	const float pm = 0.21f * u * u / 9.81f / Math::SQRT2;
	return MIN(2.828f * _wind_sea_sigma_full(), pm * wave_amplitude);
}

// The shore trains' period (s): the wind sea's peak period (JONSWAP w_p = 22 (g^2 / (U F))^(1/3), no lower than
// the fully developed 0.877 g / U) weighted by energy with swell_period on open sea; the wind sea's alone on
// enclosed water.
float PhysXWaterSurface3D::_shore_period() const {
	const float g = 9.81f;
	const float u = MAX(wind_speed, 0.5f);
	const float wp = MAX(22.0f * Math::pow(g * g / (u * MAX(get_effective_fetch(), 1.0f)), 1.0f / 3.0f), 0.877f * g / u);
	const float tw = Math::TAU / wp;
	if (surface_mesh.is_valid()) {
		return CLAMP(tw, 1.0f, 30.0f);
	}
	const float hs = swell_height / Math::SQRT2;
	const float es = hs * hs;
	const float hw = _shore_wind_sea_height();
	const float ew = hw * hw;
	return es + ew > 1e-8f ? CLAMP((es * swell_period + ew * tw) / (es + ew), 1.0f, 30.0f) : swell_period;
}

void PhysXWaterSurface3D::_update_detail_material() {
	if (water_material.is_null()) {
		return;
	}
	const bool on = detail_cascade != nullptr && detail_cascade->deriv_tex.is_valid();
	_set_shader_feature(SHADER_FEATURE_DETAIL, on);
	water_material->set_shader_parameter("detail_enabled", on);
	// The geometry carries the detail waves only on the open sea mesh with its fine near step.
	const bool open_mesh = surface_mesh.is_null() && render_extent > MAX(ocean_domain_size.x, ocean_domain_size.y) && near_mesh_step > 0.0f;
	_set_shader_feature(SHADER_FEATURE_DETAIL, on && open_mesh);
	water_material->set_shader_parameter("detail_geometry", on && open_mesh);
	water_material->set_shader_parameter("mesh_near_step", open_mesh ? near_mesh_step / (float)mesh_detail : 0.0f);
	water_material->set_shader_parameter("mesh_growth", NEAR_MESH_GROWTH);
	water_material->set_shader_parameter("mesh_open", surface_mesh.is_null() && render_extent > MAX(ocean_domain_size.x, ocean_domain_size.y));
	water_material->set_shader_parameter("mesh_core_step", MIN(ocean_domain_size.x, ocean_domain_size.y) / (float)MAX(ocean_grid_resolution * mesh_detail, 1));
	water_material->set_shader_parameter("mesh_core_half", MAX(ocean_domain_size.x, ocean_domain_size.y) * 0.5f);
	{
		// Each cascade's band of the spectrum and its mean square slope (Phillips saturation range, as
		// get_detail_slope_variance()), for the far-sea filtering. Below the spectrum's peak (k_p = 0.77 g / U^2,
		// Pierson-Moskowitz) there is little slope to hand over.
		const float g = 9.81f;
		const float u = MAX(wind_speed, 0.5f);
		const float alpha = MIN(0.076f * Math::pow(u * u / (MAX(get_effective_fetch(), 1.0f) * g), 0.22f), 0.04f);
		const float k_peak = 0.77f * g / (u * u);
		const int count = CLAMP(wave_cascades, 1, MAX_WAVE_CASCADES);
		float lo[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		float hi[4] = { 2.0f, 2.0f, 2.0f, 2.0f };
		float var[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		for (int i = 0; i < count && i < 4; i++) {
			const Vector2 size = get_wave_cascade_size(i);
			const float side = MAX(MIN(size.x, size.y), 0.1f);
			hi[i] = i == 0 ? _detail_k_min() : _cascade_split(i - 1);
			lo[i] = i + 1 < count ? _cascade_split(i) : Math::TAU / side;
			if (hi[i] <= lo[i]) {
				hi[i] = lo[i] * 1.001f;
			}
			const float from = MAX(lo[i], k_peak);
			var[i] = hi[i] > from ? 0.5f * alpha * Math::log(hi[i] / from) * wave_amplitude * wave_amplitude : 0.0f;
		}
		water_material->set_shader_parameter("cascade_k_lo", Vector4(lo[0], lo[1], lo[2], lo[3]));
		water_material->set_shader_parameter("cascade_k_hi", Vector4(hi[0], hi[1], hi[2], hi[3]));
		water_material->set_shader_parameter("cascade_variance", Vector4(var[0], var[1], var[2], var[3]));
		// Until the grids are read back (and in the editor), the spectrum's own figure.
		water_material->set_shader_parameter("crest_sigma", MAX(measured_sigma > 0.0f ? measured_sigma : _wind_sea_sigma(lo[MIN(count, 2) - 1], hi[0]), 0.02f));
	}
	if (on) {
		water_material->set_shader_parameter("detail_domain", detail_cascade->domain);
		water_material->set_shader_parameter("detail_texel", detail_cascade->domain.x / detail_resolution);
		water_material->set_shader_parameter("detail_k_min", _detail_k_min());
		water_material->set_shader_parameter("detail_variance", get_detail_slope_variance());
	}
}

void PhysXWaterSurface3D::set_detail_waves(bool p_enabled) {
	detail_waves = p_enabled;
	_rebuild();
}

// The finest cascade (cascade 0) resolves waves down to two of its texels: Nyquist k = pi N / L.
float PhysXWaterSurface3D::_detail_k_min() const {
	const float l = MAX(MIN(ocean_domain_size.x, ocean_domain_size.y), 0.1f);
	return Math::PI * _resolved_ocean_grid_resolution() / l;
}

// The detail tile keeps, like every cascade, the waves shorter than a quarter of its side: a side of 8 pi / k_min
// starts its band just where cascade 0's grid stops (5 m for 40 m on 64 texels), held to 1..8 m.
Vector2 PhysXWaterSurface3D::get_detail_wave_tile() const {
	// Detuned: cascade 0's side over this one's is 7.382 rather than 8 (see get_wave_cascade_size()).
	const float side = CLAMP(8.0f * Math::PI / _detail_k_min() * (wave_tile_breakup ? 8.0f / (7.0f + WAVE_TILE_GOLDEN_FRACTION) : 1.0f), 1.0f, 8.0f);
	return Vector2(side, side);
}

// Mean square slope of the detail band, from the Phillips saturation range of a JONSWAP sea,
// S(k) = alpha / (2 k^3) (Phillips 1958; Hasselmann et al. 1973): integral k^2 S dk = alpha / 2 ln(k2 / k1),
// with alpha = 0.076 (U^2 / (F g))^0.22 from the fetch. For the roughness the faded detail hands over.
float PhysXWaterSurface3D::get_detail_slope_variance() const {
	const float g = 9.81f;
	const float u = MAX(wind_speed, 0.5f);
	const float alpha = MIN(0.076f * Math::pow(u * u / (MAX(get_effective_fetch(), 1.0f) * g), 0.22f), 0.04f);
	const float k1 = _detail_k_min();
	const float k2 = Math::PI * detail_resolution / get_detail_wave_tile().x;
	return k2 > k1 ? 0.5f * alpha * Math::log(k2 / k1) * wave_amplitude * wave_amplitude : 0.0f;
}

// Ocean-only solvers for cascades 1.. : the same sea state on a larger tile and
// its band of the spectrum; their ripple layer is a tiny grid left resting.
void PhysXWaterSurface3D::_configure_cascades(const WaterSolver::Settings &p_base) {
	_clear_cascades();
	for (int i = 1; i < wave_cascades; i++) {
		WaveCascade *c = memnew(WaveCascade);
		WaterSolver::Settings s = p_base;
		s.grid_resolution = 8;
		s.domain_size = Vector2(8, 8);
		s.cell_depth = PackedFloat32Array();
		s.caustics_enabled = false;
		s.ocean_domain_size = get_wave_cascade_size(i);
		s.ocean_k_max = _cascade_split(i - 1);
		s.ocean_k_min = i + 1 < wave_cascades ? _cascade_split(i) : 0.0f;
		c->domain = s.ocean_domain_size;
		c->solver.set_rest_threshold(1e-3f);
		c->solver.configure(s);
		c->solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
		extra_cascades.push_back(c);
		surface_top_known = false; // until its first heights land
	}
	if (detail_waves) {
		WaveCascade *c = memnew(WaveCascade);
		WaterSolver::Settings s = p_base;
		s.grid_resolution = 8;
		s.domain_size = Vector2(8, 8);
		s.cell_depth = PackedFloat32Array();
		s.caustics_enabled = false;
		s.ocean_grid_resolution = detail_resolution;
		s.ocean_domain_size = get_detail_wave_tile();
		s.ocean_k_min = _detail_k_min();
		s.ocean_k_max = 0.0f;
		c->domain = s.ocean_domain_size;
		c->solver.set_rest_threshold(1e-3f);
		c->solver.configure(s);
		c->solver.set_foam_settings(false, choppiness, _live_foam_threshold(), foam_persistence, 0.0f, shore_undertow);
		detail_cascade = c;
	}
}

float PhysXWaterSurface3D::get_water_volume() const {
	const int n = grid_resolution;
	const float area = active_domain_size.x * active_domain_size.y;
	if (cell_depth.size() != n * n || n <= 0) {
		return MAX(depth, 0.01f) * MAX(area, 1.0f);
	}
	double v = 0.0;
	for (int i = 0; i < n * n; i++) {
		v += MAX(cell_depth[i], 0.0f);
	}
	return MAX(float(v) * area / float(n * n), 0.01f);
}

void PhysXWaterSurface3D::contract_water_add_sediment(const Vector3 &p_position, float p_mineral_kg_s, float p_ash_kg_s) {
	// A source holds its rate until its caller's next call: calls in one frame add, a later frame's replace.
	const uint64_t frame = Engine::get_singleton()->get_physics_frames();
	if (sediment_src_frame != frame) {
		sediment_src = Vector2();
		sediment_src_frame = frame;
	}
	sediment_src += Vector2(MAX(p_mineral_kg_s, 0.0f), MAX(p_ash_kg_s, 0.0f));
	sediment_src_age = 0.0f;
}

// A load dropped in at once, mixed through the body (as the sources are).
void PhysXWaterSurface3D::contract_water_add_sediment_mass(const Vector3 &p_position, float p_mineral_kg, float p_ash_kg) {
	const float volume = get_water_volume();
	if (volume <= 0.0f) {
		return;
	}
	sediment += Vector2(MAX(p_mineral_kg, 0.0f), MAX(p_ash_kg, 0.0f)) / volume;
	const float total = sediment.x + sediment.y;
	if (total > WaterSediment::MAX_LOAD) {
		sediment *= WaterSediment::MAX_LOAD / total;
	}
}

void PhysXWaterSurface3D::set_sediment(const Vector2 &p_kg_m3) {
	sediment = Vector2(MAX(p_kg_m3.x, 0.0f), MAX(p_kg_m3.y, 0.0f));
}

// The body well mixed: the load coming in spreads through its volume, and settles out on weather time (mineral
// silt within about half a day, ash in about two: water_sediment.h). Its colour goes to the shader as the medium's
// added absorption and scattering, for raster and path tracer alike.
void PhysXWaterSurface3D::_sediment_update(double p_delta) {
	double scale = 1.0;
	if (WorldContracts *wc = WorldContracts::get_singleton()) {
		const Ref<WorldWeather> ww = wc->get_weather();
		if (ww.is_valid()) {
			scale = MAX(ww->time_scale(), 0.0);
		}
	}
	const float dtw = float(p_delta * scale);
	if (sediment_src_age < 2.0f && (sediment_src.x > 0.0f || sediment_src.y > 0.0f)) {
		sediment += sediment_src * (dtw / get_water_volume());
	}
	sediment_src_age += float(p_delta);
	if (sediment.x > 0.0f || sediment.y > 0.0f) {
		sediment.x *= Math::exp(-dtw / WaterSediment::MINERAL_SETTLE_TIME);
		sediment.y *= Math::exp(-dtw / WaterSediment::ASH_SETTLE_TIME);
		if (sediment.x < 1e-7f) {
			sediment.x = 0.0f;
		}
		if (sediment.y < 1e-7f) {
			sediment.y = 0.0f;
		}
	}
	if (water_material.is_valid() && !sediment.is_equal_approx(sediment_shown)) {
		sediment_shown = sediment;
		water_material->set_shader_parameter(SNAME("sediment_absorption"), WaterSediment::absorption(sediment));
		water_material->set_shader_parameter(SNAME("sediment_scattering"), WaterSediment::scattering(sediment));
	}
}

float PhysXWaterSurface3D::contract_water_height_at(const Vector3 &p_position) const {
	// sample_depth()'s test with the surface height read once (it was read again for the answer): the depth is the
	// rest depth plus the surface's rise over rest. Before the solver's first height field (or with none, headless) the
	// surface is at rest, as sample_depth() takes it: a NaN here dropped the body from the water contract, so its
	// depth, flow and load read as no water at all.
	const float rest_y = _origin_y() + _level();
	float h = _own_height(p_position);
	if (!Math::is_finite(h)) {
		h = rest_y;
	}
	if (_rest_depth_at(p_position.x - grid_center.x, p_position.z - grid_center.y) + (h - rest_y) <= 0.0f) {
		return -Math::INF; // the world asks every body of water about every place: only an answer is a read
	}
	_note_read();
	return h;
}

float PhysXWaterSurface3D::contract_water_breaking_at(const Vector3 &p_position) const {
	if (surface_mesh.is_valid() && !is_wet(p_position)) {
		return 0.0f;
	}
	const float d = _rest_depth_at(p_position.x - grid_center.x, p_position.z - grid_center.y);
	if (d <= 0.0f) {
		return 0.0f;
	}
	float br = 0.0f;
	if (foam_enabled) {
		br = get_whitecap_target_cover() * 4.0f * _wind_sea_sigma_full();
	}
	if (shore_waves) {
		const float h0 = _shore_height();
		if (h0 > 0.0f && d < h0 / 0.78f) {
			br = MAX(br, 0.78f * d);
		}
	}
	return br;
}

void PhysXWaterSurface3D::contract_water_disturb(uint64_t p_owner, const Vector3 &p_position, float p_radius, float p_strength) {
	submit_sphere(int(p_owner & 0x7fffffff), p_position, p_radius, p_strength);
}

void PhysXWaterSurface3D::contract_water_clear(uint64_t p_owner) {
	clear_sphere(int(p_owner & 0x7fffffff));
}

void PhysXWaterSurface3D::contract_water_impulse(const Vector3 &p_position, float p_radius, float p_strength) {
	if (sample_depth(p_position) > 0.0f) {
		submit_impulse(p_position, p_radius, p_strength);
	}
}

PhysXWaterSurface3D::~PhysXWaterSurface3D() {
	if (features_store_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(features_store_task);
	}
	_breakers_stop_thread();
	_clear_body_foam();
	_clear_cascades();
}

void PhysXWaterSurface3D::set_body_foam(float p_rate) {
	body_foam = MAX(p_rate, 0.0f);
	body_contacts.foam_rate = body_foam;
	if (body_foam <= 0.0f) {
		body_foam_sources.clear();
	}
}

void PhysXWaterSurface3D::_clear_body_foam() {
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("body_foam_tex", Variant());
		water_material->set_shader_parameter("body_foam_rect", Vector4());
	}
	if (body_foam_texture.is_valid()) {
		body_foam_texture->set_texture_rd_rid(RID());
		body_foam_texture.unref();
	}
	if (body_foam_solver != nullptr) {
		memdelete(body_foam_solver);
		body_foam_solver = nullptr;
	}
	body_foam_sources.clear();
	body_foam_idle = 1e6f;
}

// White water round bodies (docs/ideas/water.md "White water round bodies in the water"): the foam body_contacts
// asks for this step goes into a foam-only wake grid round the camera (world-fixed: it stays where it was churned,
// so a running body leaves a trail), fading over foam_persistence like the whitecaps. Stepped only while foam is on it.
void PhysXWaterSurface3D::_update_body_foam(double p_delta) {
	if (!body_foam_sources.is_empty()) {
		body_foam_idle = 0.0f;
	} else {
		body_foam_idle += (float)p_delta;
	}
	// Nothing churned in for long enough that what was there has faded (e^-8): stop stepping.
	if (body_foam_idle > 8.0f * foam_persistence + 1.0f) {
		if (body_foam_solver != nullptr && water_material.is_valid()) {
			water_material->set_shader_parameter("body_foam_rect", Vector4());
		}
		return;
	}
	if (body_foam_solver == nullptr) {
		body_foam_solver = memnew(WaterWakeSolver);
		if (!body_foam_solver->is_available()) {
			memdelete(body_foam_solver);
			body_foam_solver = nullptr;
			body_foam_idle = 1e6f;
			return;
		}
		body_foam_solver->build(BODY_FOAM_CELLS, BODY_FOAM_SIZE, false);
		body_foam_texture.instantiate();
		body_foam_texture->set_texture_rd_rid(body_foam_solver->get_height_texture_rd_rid());
	}
	// Centred on the camera (the foam is only seen near it), else on the bodies.
	Vector2 center;
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (cam != nullptr) {
		const Vector3 c = cam->get_global_position();
		center = Vector2(c.x, c.z);
	} else if (!body_foam_sources.is_empty()) {
		center = body_foam_sources.begin()->value.world_xz;
	} else {
		center = grid_center;
	}
	Vector<WaterWakeSolver::Source> sources;
	for (const KeyValue<int, WaterWakeSolver::Source> &kv : body_foam_sources) {
		if (sources.size() >= WaterWakeSolverGPU::MAX_SOURCES) {
			break;
		}
		sources.push_back(kv.value);
	}
	// Foam only: no dips, no hull, no pushing; the wave equation stays flat. The slope test never fires.
	WaterWakeSolver::Tick tick;
	tick.delta = (float)p_delta;
	tick.center = center;
	tick.sources = sources;
	tick.wave_speed = 1.0f;
	tick.damping = 4.0f;
	tick.foam_persistence = foam_persistence;
	tick.foam_slope = 1e6f;
	tick.foam_slope_gain = 0.0f;
	tick.bow = center;
	tick.stern = center;
	tick.hull_half_beam = 0.0f;
	body_foam_solver->queue_tick(tick);
	body_foam_solver->flush();
	if (water_material.is_valid()) {
		const Vector2 o = body_foam_solver->get_origin();
		if (water_material->get_shader_parameter("body_foam_tex") != Variant(body_foam_texture)) {
			water_material->set_shader_parameter("body_foam_tex", body_foam_texture);
		}
		water_material->set_shader_parameter("body_foam_rect", Vector4(o.x, o.y, body_foam_solver->get_size(), 0.0f));
	}
}

void PhysXWaterSurface3D::set_shore_waves(bool p_enabled) {
	shore_waves = p_enabled;
	_bake_shore_waves();
}

// Deprecated aliases of the one swell (swell_height, swell_period): shore_wave_height was the shore trains' rms
// height, H_rms = H_s / sqrt(2).
void PhysXWaterSurface3D::set_shore_wave_height(float p_height) {
	set_swell_height(MAX(p_height, 0.0f) * Math::SQRT2);
}

float PhysXWaterSurface3D::get_shore_wave_height() const {
	return swell_height / Math::SQRT2;
}

void PhysXWaterSurface3D::set_shore_wave_period(float p_period) {
	set_swell_period(p_period);
}

float PhysXWaterSurface3D::get_shore_wave_period() const {
	return swell_period;
}

void PhysXWaterSurface3D::set_shore_wave_curl(float p_curl) {
	shore_wave_curl = CLAMP(p_curl, 0.0f, 1.5f);
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("shore_curl", shore_wave_curl);
	}
}

void PhysXWaterSurface3D::set_shore_wave_groups(float p_groups) {
	shore_wave_groups = CLAMP(p_groups, 0.0f, 1.0f);
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("shore_groups", shore_wave_groups);
	}
}

void PhysXWaterSurface3D::set_shore_wave_direction(Vector2 p_direction) {
	shore_wave_direction = p_direction;
	_bake_shore_waves();
}

static float _flow_value_noise(float p_x, float p_y);

// Wavenumber for angular frequency w in depth h: w^2 = g k tanh(k h), by
// Fenton and McKee's (1990) explicit approximation (within 1.5%).
// Smooth value noise (0..1) for the shore bake.
static float _shore_hash(int p_x, int p_y, int p_seed) {
	uint32_t h = uint32_t(p_x) * 374761393u + uint32_t(p_y) * 668265263u + uint32_t(p_seed) * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return float((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
}

static float _shore_noise(float p_x, float p_y, int p_seed) {
	const float fx = Math::floor(p_x), fy = Math::floor(p_y);
	const int ix = int(fx), iy = int(fy);
	float ux = p_x - fx, uy = p_y - fy;
	ux = ux * ux * (3.0f - 2.0f * ux);
	uy = uy * uy * (3.0f - 2.0f * uy);
	const float a = _shore_hash(ix, iy, p_seed), b = _shore_hash(ix + 1, iy, p_seed);
	const float c = _shore_hash(ix, iy + 1, p_seed), d = _shore_hash(ix + 1, iy + 1, p_seed);
	return Math::lerp(Math::lerp(a, b, ux), Math::lerp(c, d, ux), uy);
}

static float _shore_k(float p_omega, float p_h) {
	const float k_deep = p_omega * p_omega / 9.81f;
	const float x = k_deep * MAX(p_h, 1e-3f);
	return k_deep / Math::pow(Math::tanh(Math::pow(x, 0.75f)), 2.0f / 3.0f);
}

// Group velocity in depth h.
static float _shore_cg(float p_omega, float p_h) {
	const float k = _shore_k(p_omega, p_h);
	const float kh = MIN(k * MAX(p_h, 1e-3f), 20.0f);
	return 0.5f * (p_omega / k) * (1.0f + 2.0f * kh / Math::sinh(2.0f * kh));
}

// exp(x) for the small arguments of _shore_round_fronts(), within 2% over +-2.
static _FORCE_INLINE_ float _shore_exp(float p_x) {
	float x = CLAMP(p_x, -8.0f, 8.0f);
	x = 1.0f + x * (0.125f + x * (1.0f / 128.0f));
	x *= x;
	x *= x;
	return x * x;
}

// The eikonal equation keeps the front that arrives first and nothing of the others, so where two fronts meet (the lee of
// a pier or an island) the direction of travel flips from one cell to the next: a hard line in the water. Real waves
// diffract there. With a little viscosity, |grad phase|^2 - VISCOSITY laplacian(phase) = k^2, the fronts round into each
// other and a straight wave still climbs by k. The Hopf-Cole form phase = -VISCOSITY ln(psi) makes that linear,
// VISCOSITY^2 laplacian(psi) = k^2 psi (Varadhan 1967; Gurumoorthy and Rangarajan 2009 for the eikonal equation), and
// solving it for each cell relative to itself keeps psi from running out of range (a log domain Gauss-Seidel sweep,
// ordered as the eikonal's own). Where a neighbour is land, or past the grid, the wave runs on as it goes there, so
// neither a wall nor a beach bends it; nothing comes out of land. Two rounds round a meeting line over a few cells.
static void _shore_round_fronts(float *r_phase, const float *p_k, int p_n, const Vector2 &p_cell) {
	constexpr float VISCOSITY = 0.8f;
	constexpr float INV = 1.0f / VISCOSITY;
	const float cx = float(p_cell.x);
	const float cz = float(p_cell.y);
	const float wx = 1.0f / (cx * cx);
	const float wz = 1.0f / (cz * cz);
	struct Cell {
		float to_left, to_right, to_near, to_far; // phase step where that neighbour is no water
		float scale; // 0: not solved (land, not reached, or where the waves come in)
	};
	LocalVector<Cell> cells;
	cells.resize(p_n * p_n);
	auto wet = [&](int x, int z) {
		return x >= 0 && z >= 0 && x < p_n && z < p_n && p_k[z * p_n + x] > 0.0f && Math::is_finite(r_phase[z * p_n + x]);
	};
	auto slope = [&](int c, bool p_before, bool p_after, int p_step, float p_h) {
		const float before = p_before ? r_phase[c - p_step] : r_phase[c];
		const float after = p_after ? r_phase[c + p_step] : r_phase[c];
		return (after - before) / (p_h * MAX(int(p_before) + int(p_after), 1));
	};
	for (int z = 0; z < p_n; z++) {
		for (int x = 0; x < p_n; x++) {
			const int c = z * p_n + x;
			Cell &o = cells[c];
			o.scale = 0.0f;
			if (!wet(x, z)) {
				continue;
			}
			float gx = slope(c, wet(x - 1, z), wet(x + 1, z), 1, cx);
			float gz = slope(c, wet(x, z - 1), wet(x, z + 1), p_n, cz);
			if ((x == 0 && gx > 0.0f) || (x == p_n - 1 && gx < 0.0f) || (z == 0 && gz > 0.0f) || (z == p_n - 1 && gz < 0.0f)) {
				continue;
			}
			const float k = p_k[c];
			const float len = Math::sqrt(gx * gx + gz * gz);
			if (len > k) {
				gx *= k / len;
				gz *= k / len;
			}
			o.to_left = (x == 0 ? -gx : MAX(-gx, 0.0f)) * cx;
			o.to_right = (x == p_n - 1 ? gx : MAX(gx, 0.0f)) * cx;
			o.to_near = (z == 0 ? -gz : MAX(-gz, 0.0f)) * cz;
			o.to_far = (z == p_n - 1 ? gz : MAX(gz, 0.0f)) * cz;
			// The last term is the differences' own error on a plane wave.
			const float qx = gx * gx * INV * INV;
			const float qz = gz * gz * INV * INV;
			o.scale = 1.0f / (2.0f * wx + 2.0f * wz + k * k * INV * INV + (qx * qx * cx * cx + qz * qz * cz * cz) / 12.0f);
		}
	}
	for (int sweep = 0; sweep < 8; sweep++) {
		const bool x_back = sweep & 1;
		const bool z_back = sweep & 2;
		for (int zi = 0; zi < p_n; zi++) {
			const int z = z_back ? p_n - 1 - zi : zi;
			for (int xi = 0; xi < p_n; xi++) {
				const int x = x_back ? p_n - 1 - xi : xi;
				const int c = z * p_n + x;
				const Cell &o = cells[c];
				if (o.scale <= 0.0f) {
					continue;
				}
				const float here = r_phase[c];
				const float left = wet(x - 1, z) ? r_phase[c - 1] - here : o.to_left;
				const float right = wet(x + 1, z) ? r_phase[c + 1] - here : o.to_right;
				const float near = wet(x, z - 1) ? r_phase[c - p_n] - here : o.to_near;
				const float far = wet(x, z + 1) ? r_phase[c + p_n] - here : o.to_far;
				const float psi = o.scale * (wx * (_shore_exp(-left * INV) + _shore_exp(-right * INV)) + wz * (_shore_exp(-near * INV) + _shore_exp(-far * INV)));
				r_phase[c] = here - VISCOSITY * Math::log(psi);
			}
		}
	}
}

// Shore waves over the measured seabed, per ripple cell. The phase obeys the
// eikonal equation of ray theory, |grad phase| = k(h), solved by fast sweeping
// (Zhao 2005) from the edges the waves come in through, so the crests slow and
// turn to follow the depth contours (refraction) and bunch up in the shallows.
// The height follows energy flux (shoaling, H = H0 sqrt(cg0 / cg)), capped at
// the breaker limit 0.78 h; past the point where it reaches it the wave is a
// breaking bore. Where the water is deeper than a quarter wavelength the
// shore waves fade out and the FFT ocean carries the sea alone.
void PhysXWaterSurface3D::_bake_shore_waves() {
	_breakers_join(); // (the lips' build reads it)
	shore_bake_serial++;
	shore_crest = 0.0f;
	const int n = grid_resolution;
	if (!shore_waves || cell_depth.size() != n * n || n < 4) {
		for (int t = 0; t < SHORE_TRAINS; t++) {
			shore_phase[t].clear();
			shore_height[t].clear();
			shore_grad_x[t].clear();
			shore_grad_z[t].clear();
			shore_stage[t].clear();
		}
		shore_iribarren.clear();
		_update_shore_material();
		_update_cull_box();
		return;
	}
	const Vector2 cell = active_domain_size / (real_t)n;
	const float cell_x = float(cell.x);
	const float cell_z = float(cell.y);
	// The surf comes in with the swell (open sea) or the wind (enclosed water's own wind sea).
	const Vector2 sea_dir = surface_mesh.is_null() && swell_direction.length_squared() > 1e-8f ? swell_direction : wind_direction;
	Vector2 dir0 = shore_wave_direction.length_squared() > 1e-8f ? shore_wave_direction.normalized() : sea_dir.normalized();
	if (dir0.length_squared() < 1e-8f) {
		dir0 = Vector2(1, 0);
	}
	const float *dw = cell_depth.ptr();
	shore_baked_height = _shore_height();
	shore_baked_period = _shore_period();
	const bool open_from_all_sides = open_sea_beyond && shore_wave_direction.length_squared() < 1e-8f;
	float crests[SHORE_TRAINS] = {}; // The trains are baked side by side: each writes its own.
	auto bake_train = [&](int t) {
		// The second train: a little longer, lower and from a few degrees round,
		// so the two beat into sets.
		const float period = shore_baked_period * (t == 0 ? 1.0f : 1.13f);
		const float h0 = shore_baked_height * (t == 0 ? 1.0f : 0.6f);
		const Vector2 dir = t == 0 ? dir0 : dir0.rotated(0.14f);
		const float omega = Math::TAU / period;
		shore_omega[t] = omega;
		const float k_deep = omega * omega / 9.81f;
		const float cg_deep = 9.81f / (2.0f * omega);
		Vector<float> &phase = shore_phase[t];
		phase.resize(n * n);
		float *pw = phase.ptrw();
		LocalVector<float> k_cell;
		k_cell.resize(n * n);
		for (int i = 0; i < n * n; i++) {
			pw[i] = Math::INF;
			k_cell[i] = dw[i] > 0.02f ? _shore_k(omega, dw[i]) : 0.0f;
		}
		// Sources: wet cells on the edges the waves come in through, with the
		// incoming plane wave's phase.
		const Vector2 grid_min = -active_domain_size * 0.5f;
		auto pos = [&](int x, int z) { return grid_min + Vector2(x + 0.5f, z + 0.5f) * cell; };
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				if (k_cell[z * n + x] <= 0.0f) {
					continue;
				}
				const bool edge = x == 0 || z == 0 || x == n - 1 || z == n - 1;
				if (open_from_all_sides) {
					// Open sea all round the square (a generated world's sea): the swell reaches every coast from the
					// sea in front of it, wrapping round as it refracts, not only the coasts that face the wind (a beach
					// running along the wind drew no surf at all). Fronts start parallel to the square's edges; the
					// shelf turns them to the depth contours. The lee coasts get a lower swell (below).
					if (edge) {
						pw[z * n + x] = 0.0f;
					}
					continue;
				}
				const bool in = (x == 0 && dir.x > 0.05f) || (x == n - 1 && dir.x < -0.05f) || (z == 0 && dir.y > 0.05f) || (z == n - 1 && dir.y < -0.05f);
				if (in) {
					pw[z * n + x] = k_deep * pos(x, z).dot(dir);
				}
			}
		}
		// Fast sweeping: four orderings, a few rounds.
		for (int round = 0; round < 3; round++) {
			for (int sweep = 0; sweep < 4; sweep++) {
				const int x0 = (sweep & 1) ? n - 1 : 0;
				const int dx = (sweep & 1) ? -1 : 1;
				const int z0 = (sweep & 2) ? n - 1 : 0;
				const int dz = (sweep & 2) ? -1 : 1;
				for (int zi = 0, z = z0; zi < n; zi++, z += dz) {
					for (int xi = 0, x = x0; xi < n; xi++, x += dx) {
						const int i = z * n + x;
						const float f = k_cell[i];
						if (f <= 0.0f) {
							continue;
						}
						const float a = MIN(x > 0 ? pw[i - 1] : Math::INF, x < n - 1 ? pw[i + 1] : Math::INF);
						const float b = MIN(z > 0 ? pw[i - n] : Math::INF, z < n - 1 ? pw[i + n] : Math::INF);
						if (!Math::is_finite(a) && !Math::is_finite(b)) {
							continue;
						}
						float v;
						// (v - a)^2 / cx^2 + (v - b)^2 / cz^2 = k^2, or along one axis where that has no answer past both.
						v = MIN(a + f * cell_x, b + f * cell_z);
						if (Math::is_finite(a) && Math::is_finite(b)) {
							const float across = f * f * (cell_x * cell_x + cell_z * cell_z) - (a - b) * (a - b);
							if (across >= 0.0f) {
								const float both = (a * cell_z * cell_z + b * cell_x * cell_x + cell_x * cell_z * Math::sqrt(across)) / (cell_x * cell_x + cell_z * cell_z);
								if (both >= MAX(a, b)) {
									v = both;
								}
							}
						}
						if (v < pw[i]) {
							pw[i] = v;
						}
					}
				}
			}
		}
		_shore_round_fronts(pw, k_cell.ptr(), n, cell);
		// Dry cells (and any the waves can't reach) take their wet neighbours'
		// phase, so the texture blends smoothly up to the waterline.
		for (int pass = 0; pass < 6; pass++) {
			Vector<float> next = phase;
			float *nw = next.ptrw();
			for (int z = 0; z < n; z++) {
				for (int x = 0; x < n; x++) {
					const int i = z * n + x;
					if (Math::is_finite(pw[i])) {
						continue;
					}
					float sum = 0.0f;
					int used = 0;
					const int nb[4] = { x > 0 ? i - 1 : -1, x < n - 1 ? i + 1 : -1, z > 0 ? i - n : -1, z < n - 1 ? i + n : -1 };
					for (int j : nb) {
						if (j >= 0 && Math::is_finite(pw[j])) {
							sum += pw[j];
							used++;
						}
					}
					if (used > 0) {
						nw[i] = sum / used;
					}
				}
			}
			phase = next;
			pw = phase.ptrw();
		}
		for (int i = 0; i < n * n; i++) {
			if (!Math::is_finite(pw[i])) {
				pw[i] = 0.0f;
			}
		}
		// Short crests: a real swell spreads over a few degrees of direction, so its crests are never ruler-straight
		// lines across a straight beach (they bend and break unevenly along their length). The phase wanders by up
		// to about a fifth of a wave over a few wavelengths along the crest; the gradient below follows it. Without
		// it a plunging wave's crest and the trough where its lip lands ran as one straight line down the beach.
		{
			const float wl = Math::TAU / k_deep;
			const Vector2 along(-dir.y, dir.x);
			for (int z = 0; z < n; z++) {
				for (int x = 0; x < n; x++) {
					const Vector2 p = pos(x, z) + grid_center;
					const float u = p.dot(along) / MAX(1.5f * wl, 1.0f);
					const float v = p.dot(dir) / MAX(4.0f * wl, 1.0f);
					const float w = 0.65f * _shore_noise(u, v, 11 + t) + 0.35f * _shore_noise(2.3f * u + 5.1f, 2.3f * v, 29 + t);
					pw[z * n + x] += 1.3f * (w - 0.5f) * 2.0f;
				}
			}
		}
		// Gradient (k times the direction of travel) and height.
		Vector<float> &gx = shore_grad_x[t];
		Vector<float> &gz = shore_grad_z[t];
		Vector<float> &hh = shore_height[t];
		Vector<float> &st = shore_stage[t];
		gx.resize(n * n);
		gz.resize(n * n);
		hh.resize(n * n);
		st.resize(n * n);
		const float wavelength_deep = Math::TAU / k_deep;
		float highest = 0.0f;
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const int i = z * n + x;
				const int xl = MAX(x - 1, 0), xr = MIN(x + 1, n - 1);
				const int zl = MAX(z - 1, 0), zr = MIN(z + 1, n - 1);
				Vector2 g((pw[z * n + xr] - pw[z * n + xl]) / ((xr - xl) * cell.x), (pw[zr * n + x] - pw[zl * n + x]) / ((zr - zl) * cell.y));
				// Keep |g| = k where wet (finite differences across the waterline aren't).
				const float k = k_cell[i] > 0.0f ? k_cell[i] : k_deep;
				g = g.length_squared() > 1e-10f ? g.normalized() * k : dir * k;
				gx.write[i] = g.x;
				gz.write[i] = g.y;
				const float h = dw[i];
				float height = 0.0f;
				// Past the break point the wave is a bore: stage 3 on dry sand.
				float stage = 3.0f;
				if (h > 0.02f) {
					const float shoal = Math::sqrt(cg_deep / MAX(_shore_cg(omega, h), 1e-3f));
					// Deep water: the FFT ocean's swell, not these.
					const float deep_fade = 1.0f - Math::smoothstep(0.25f * wavelength_deep, 0.5f * wavelength_deep, h);
					// From all sides: the swell's own direction still sets how much reaches a coast (the wind's
					// side full, the lee a little under half, as the spread swell bends round into it).
					const float face = open_from_all_sides ? 0.45f + 0.55f * Math::smoothstep(-0.3f, 0.7f, float((g / k).dot(dir))) : 1.0f;
					const float unbroken = h0 * shoal * deep_fade * face;
					height = MIN(unbroken, BREAKER_INDEX * h);
					stage = unbroken / (BREAKER_INDEX * h);
					// The highest wave of a set is 5 / sqrt(5) times the train's (shore_wave_set()), and shore_wave() puts at
					// most 0.66 of a wave's height over the still water, once it breaks.
					highest = MAX(highest, 0.66f * MIN((float)Math::sqrt(5.0f) * unbroken, BREAKER_INDEX * h));
				}
				hh.write[i] = height;
				st.write[i] = stage;
			}
		}
		crests[t] = highest;
	};
	// Each train writes its own maps, so they are worked out side by side.
	struct Trains {
		static void bake(void *p_train, uint32_t p_index) {
			(*static_cast<decltype(bake_train) *>(p_train))(int(p_index));
		}
	};
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	pool->wait_for_group_task_completion(pool->add_native_group_task(&Trains::bake, &bake_train, SHORE_TRAINS, -1, true, SNAME("ShoreWaves")));
	for (float crest : crests) {
		shore_crest += crest;
	}
	// Surf similarity (Iribarren) number per cell, xi = tan(beta) / sqrt(H0 / L0),
	// from the beach slope over the cell and its neighbours (Battjes 1974).
	{
		const float l0 = 9.81f * shore_baked_period * shore_baked_period / Math::TAU;
		const float steep = Math::sqrt(MAX(shore_baked_height, 0.01f) / MAX(l0, 0.1f));
		LocalVector<float> slope;
		slope.resize(n * n);
		auto dep = [&](int x, int z) {
			const float d = dw[CLAMP(z, 0, n - 1) * n + CLAMP(x, 0, n - 1)];
			return d < WaterSolver::WALL_DEPTH * 0.5f ? 0.0f : CLAMP(d, -1.0f, 50.0f);
		};
		// A wall (a quay, a pier, a rock) is no beach: its step is left out of the slope the waves break over, which made
		// them curl up along it and end there as if cut. How far each cell is from the nearest one, for the curl below.
		LocalVector<float> wall_dist;
		wall_dist.resize(n * n);
		auto is_step = [](float p_drop, float p_cell) { return p_drop > MAX(0.4f, 1.5f * p_cell); };
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const float here = dep(x, z);
				bool wall = false;
				auto side = [&](int p_x, int p_z, float p_cell) {
					const float there = dep(p_x, p_z);
					wall = wall || (here > 0.0f && there <= 0.0f && is_step(here - there, p_cell));
					return is_step(Math::abs(here - there), p_cell) ? here : there;
				};
				const float sx = (side(x + 1, z, cell.x) - side(x - 1, z, cell.x)) / (2.0f * cell.x);
				const float sz = (side(x, z + 1, cell.y) - side(x, z - 1, cell.y)) / (2.0f * cell.y);
				slope[z * n + x] = Math::sqrt(sx * sx + sz * sz);
				wall_dist[z * n + x] = wall ? 0.0f : 1e6f;
			}
		}
		// Two sweeps of the distance over the grid (Rosenfeld and Pfaltz 1966).
		const float across = Math::sqrt(cell.x * cell.x + cell.y * cell.y);
		for (int pass = 0; pass < 2; pass++) {
			const int by = pass == 0 ? 1 : -1;
			for (int k = 0; k < n * n; k++) {
				const int i = pass == 0 ? k : n * n - 1 - k;
				const int x = i % n;
				const int z = i / n;
				float d = wall_dist[i];
				const bool has_x = x - by >= 0 && x - by < n;
				const bool has_back = x + by >= 0 && x + by < n;
				if (has_x) {
					d = MIN(d, wall_dist[i - by] + (float)cell.x);
				}
				if (z - by >= 0 && z - by < n) {
					d = MIN(d, wall_dist[i - by * n] + (float)cell.y);
					if (has_x) {
						d = MIN(d, wall_dist[i - by * n - by] + across);
					}
					if (has_back) {
						d = MIN(d, wall_dist[i - by * n + by] + across);
					}
				}
				wall_dist[i] = d;
			}
		}
		shore_iribarren.resize(n * n);
		float *xw = shore_iribarren.ptrw();
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				float sum = 0.0f;
				int used = 0;
				for (int dz = -1; dz <= 1; dz++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int xx = x + dx, zz = z + dz;
						if (xx >= 0 && xx < n && zz >= 0 && zz < n) {
							sum += slope[zz * n + xx];
							used++;
						}
					}
				}
				float xi = (sum / MAX(used, 1)) / steep;
				// The curl dies down over the last metres before a wall (it plunges from 0.35 up to 0.6).
				const float from_wall = wall_dist[z * n + x] / 3.0f;
				if (from_wall < 1.0f) {
					xi = MIN(xi, Math::lerp(0.35f, 0.6f, from_wall));
				}
				xw[z * n + x] = xi;
			}
		}
	}
	_update_shore_material();
	_update_cull_box();
}

// The material's shore_per_wave().
static void _shore_per_wave(float p_r, float &r_height, float &r_stage) {
	const float sb = r_stage;
	if (sb < 2.99f) {
		r_height *= MIN(p_r * sb, 1.0f) / MAX(MIN(sb, 1.0f), 1e-3f);
		r_stage = p_r * sb;
	}
}

// The highest crest shore waves reach within p_reach metres of each cell: a set's largest wave (shore_per_wave() at the
// largest group factor), whose breaking crest stands two thirds over the mean level, both trains on top of each other.
Vector<float> PhysXWaterSurface3D::_shore_crest_near(float p_reach) const {
	const int n = grid_resolution;
	const float r_max = MAX(Math::lerp(1.0f, 2.2360680f, shore_wave_groups), 1.0f);
	Vector<float> crest;
	crest.resize_initialized(n * n);
	float *cw = crest.ptrw();
	for (int t = 0; t < SHORE_TRAINS; t++) {
		if (shore_height[t].size() != n * n || shore_stage[t].size() != n * n) {
			continue;
		}
		for (int i = 0; i < n * n; i++) {
			float height = shore_height[t][i];
			float stage = shore_stage[t][i];
			_shore_per_wave(r_max, height, stage);
			cw[i] += 0.7f * height;
		}
	}
	// The largest value in a square window, along x and then z, by doubling the window (one cell more than the reach: the
	// texture is read between cells).
	Vector<float> line;
	line.resize(n);
	float *lw = line.ptrw();
	for (int axis = 0; axis < 2; axis++) {
		const float cell = (axis == 0 ? active_domain_size.x : active_domain_size.y) / n;
		const int radius = MIN((int)Math::ceil(p_reach / MAX(cell, 1e-3f)) + 1, n);
		const int step = axis == 0 ? 1 : n;
		const int next = axis == 0 ? n : 1;
		for (int k = 0; k < n; k++) {
			float *row = cw + k * next;
			for (int done = 0, by = 1; done < radius; done += by, by = MIN(by * 2, radius - done)) {
				for (int i = 0; i < n; i++) {
					lw[i] = MAX(row[i * step], MAX(row[MAX(i - by, 0) * step], row[MIN(i + by, n - 1) * step]));
				}
				for (int i = 0; i < n; i++) {
					row[i * step] = lw[i];
				}
			}
		}
	}
	return crest;
}

void PhysXWaterSurface3D::_update_shore_material() {
	if (water_material.is_null()) {
		return;
	}
	const int n = grid_resolution;
	const bool on = shore_waves && shore_phase[0].size() == n * n && shore_phase[1].size() == n * n && shore_iribarren.size() == n * n;
	_set_shader_feature(SHADER_FEATURE_SHORE_WAVES, on);
	water_material->set_shader_parameter("shore_waves_enabled", on);
	if (!on) {
		solver.set_shore_waves(RID(), false, Vector2(), 0.0f, 0.0f);
		return;
	}
	Vector<uint8_t> a_bytes;
	Vector<uint8_t> b_bytes;
	Vector<uint8_t> c_bytes;
	a_bytes.resize(n * n * 16);
	b_bytes.resize(n * n * 16);
	c_bytes.resize(n * n * 16);
	float *a = (float *)a_bytes.ptrw();
	float *b = (float *)b_bytes.ptrw();
	float *cc = (float *)c_bytes.ptrw();
	const Vector<float> crest_near = _shore_crest_near(6.5f);
	const float *crest = crest_near.ptr();
	for (int i = 0; i < n * n; i++) {
		a[i * 4 + 0] = shore_phase[0][i];
		a[i * 4 + 1] = shore_height[0][i];
		a[i * 4 + 2] = shore_phase[1][i];
		a[i * 4 + 3] = shore_height[1][i];
		b[i * 4 + 0] = shore_grad_x[0][i];
		b[i * 4 + 1] = shore_grad_z[0][i];
		b[i * 4 + 2] = shore_grad_x[1][i];
		b[i * 4 + 3] = shore_grad_z[1][i];
		cc[i * 4 + 0] = shore_stage[0][i];
		cc[i * 4 + 1] = shore_stage[1][i];
		cc[i * 4 + 2] = shore_iribarren[i];
		cc[i * 4 + 3] = crest[i];
	}
	Ref<Image> ia = Image::create_from_data(n, n, false, Image::FORMAT_RGBAF, a_bytes);
	Ref<Image> ib = Image::create_from_data(n, n, false, Image::FORMAT_RGBAF, b_bytes);
	Ref<Image> ic = Image::create_from_data(n, n, false, Image::FORMAT_RGBAF, c_bytes);
	const Ref<Image> cells = ia; // the swash reads cell by cell
	const int factor = WaterSolver::get_smooth_grid_factor(n);
	if (factor > 0) {
		const int fine = n * factor;
		for (Ref<Image> *image : { &ia, &ib, &ic }) {
			Vector<uint8_t> smooth;
			smooth.resize(fine * fine * 16);
			WaterSolver::smooth_grid((const float *)(*image)->ptr(), n, 4, factor, (float *)smooth.ptrw());
			*image = Image::create_from_data(fine, fine, false, Image::FORMAT_RGBAF, smooth);
			if (image != &ia) { // (the phases need all their bits)
				(*image)->convert(Image::FORMAT_RGBAH);
			}
		}
		if (shore_wave_cells.is_valid() && shore_wave_cells->get_width() == n) {
			shore_wave_cells->update(cells);
		} else {
			shore_wave_cells = ImageTexture::create_from_image(cells);
		}
	}
	if (shore_wave_tex_a.is_valid() && shore_wave_tex_a->get_width() == ia->get_width()) {
		shore_wave_tex_a->update(ia);
		shore_wave_tex_b->update(ib);
		shore_wave_tex_c->update(ic);
	} else {
		shore_wave_tex_a = ImageTexture::create_from_image(ia);
		shore_wave_tex_b = ImageTexture::create_from_image(ib);
		shore_wave_tex_c = ImageTexture::create_from_image(ic);
	}
	water_material->set_shader_parameter("shore_wave_tex_a", shore_wave_tex_a);
	water_material->set_shader_parameter("shore_wave_tex_b", shore_wave_tex_b);
	water_material->set_shader_parameter("shore_wave_tex_c", shore_wave_tex_c);
	water_material->set_shader_parameter("shore_curl", shore_wave_curl);
	water_material->set_shader_parameter("shore_groups", shore_wave_groups);
	water_material->set_shader_parameter("shore_wave_omega", Vector2(shore_omega[0], shore_omega[1]));
	// The swash runs the breaking waves up the sand: it reads the same
	// phases and heights, on the render thread.
	const float l0 = 9.81f * shore_baked_period * shore_baked_period / Math::TAU;
	solver.set_shore_waves(RS::get_singleton()->texture_get_rd_texture((factor > 0 ? shore_wave_cells : shore_wave_tex_a)->get_rid()), true,
			Vector2(shore_omega[0], shore_omega[1]), shore_baked_height, l0);
}

// As the shader's shore_wave() (height only, at the resting point: the shore
// waves' horizontal sway is left out here).
// The material's shore_front_warp().
static float _shore_front_warp(float p_u, float p_back, float &r_dps) {
	const float uw = p_u - (float)Math::TAU * Math::floor((p_u + (float)Math::PI) / (float)Math::TAU);
	const float uc = (float)Math::PI * (2.0f * p_back - 1.0f);
	if (uw < uc) {
		r_dps = 0.5f / p_back;
		return -(float)Math::PI + (uw + (float)Math::PI) * r_dps;
	}
	r_dps = 0.5f / (1.0f - p_back);
	return (uw - uc) * r_dps;
}

// The material's shore_wave_set(): this wave's height over the train's (rms) height.
// One grid cell's lookup (indices and weights), shared by every grid read at the same point.
struct _BilinearCell {
	int i00, i10, i01, i11;
	float fx, fz;
};

static _FORCE_INLINE_ _BilinearCell _bilinear_cell(int p_n, Vector2 p_domain, float p_world_x, float p_world_z, bool p_repeat) {
	const float gx = (p_world_x / (p_domain.x * 0.5f) + 1.0f) * 0.5f * p_n - 0.5f;
	const float gz = (p_world_z / (p_domain.y * 0.5f) + 1.0f) * 0.5f * p_n - 0.5f;
	int x0, z0, x1, z1;
	float fx, fz;
	if (p_repeat) {
		const float flx = floorf(gx);
		const float flz = floorf(gz);
		x0 = (((int)flx % p_n) + p_n) % p_n;
		z0 = (((int)flz % p_n) + p_n) % p_n;
		// The next cell, wrapped: the same as wrapping floor + 1.
		x1 = x0 + 1 == p_n ? 0 : x0 + 1;
		z1 = z0 + 1 == p_n ? 0 : z0 + 1;
		fx = gx - flx;
		fz = gz - flz;
	} else {
		x0 = CLAMP((int)floorf(gx), 0, p_n - 1);
		z0 = CLAMP((int)floorf(gz), 0, p_n - 1);
		x1 = CLAMP(x0 + 1, 0, p_n - 1);
		z1 = CLAMP(z0 + 1, 0, p_n - 1);
		fx = CLAMP(gx - x0, 0.0f, 1.0f);
		fz = CLAMP(gz - z0, 0.0f, 1.0f);
	}
	return { z0 * p_n + x0, z0 * p_n + x1, z1 * p_n + x0, z1 * p_n + x1, fx, fz };
}

static _FORCE_INLINE_ float _bilinear_read(const float *p_grid, const _BilinearCell &p_c, int p_stride = 1) {
	return Math::lerp(Math::lerp(p_grid[p_c.i00 * p_stride], p_grid[p_c.i10 * p_stride], p_c.fx), Math::lerp(p_grid[p_c.i01 * p_stride], p_grid[p_c.i11 * p_stride], p_c.fx), p_c.fz);
}

float PhysXWaterSurface3D::_shore_wave_set(float p_theta, int p_train) const {
	static const float freq[5] = { -0.446f, -0.207f, 0.025f, 0.295f, 0.490f };
	static const float phase[5] = { 0.0f, 2.1f, 4.4f, 1.3f, 5.6f };
	static const float seed[5] = { 1.7f, 3.1f, 0.7f, 2.3f, 4.9f };
	const float x = p_theta * 0.159154943f;
	float re = 0.0f, im = 0.0f;
	for (int j = 0; j < 5; j++) {
		const float a = freq[j] * x + phase[j] + seed[j] * p_train;
		re += Math::cos(a);
		im += Math::sin(a);
	}
	return Math::lerp(1.0f, Math::sqrt(re * re + im * im) * 0.4472136f, shore_wave_groups);
}

float PhysXWaterSurface3D::_shore_eta_at(float p_x, float p_z, float *r_rate) const {
	if (r_rate != nullptr) {
		*r_rate = 0.0f;
	}
	const int n = grid_resolution;
	if (!shore_waves || shore_phase[0].size() != n * n || shore_phase[1].size() != n * n) {
		return 0.0f;
	}
	const float inside = 1.0f - Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(p_x / active_domain_size.x), Math::abs(p_z / active_domain_size.y))));
	if (inside <= 0.0f) {
		return 0.0f;
	}
	// Every grid read here is n x n over the same square at the same point: one cell lookup serves them all (the
	// same values as reading each, an empty grid reading 0).
	const _BilinearCell cell = _bilinear_cell(n, active_domain_size, p_x, p_z, false);
	auto read = [&cell](const Vector<float> &p_grid) {
		return p_grid.is_empty() ? 0.0f : _bilinear_read(p_grid.ptr(), cell);
	};
	const float depth = MAX(read(cell_depth), 0.0f);
	const float wx = p_x + grid_center.x, wz = p_z + grid_center.y;
	const float time = (float)Math::fmod(water_time, 3600.0);
	const float vary = 0.55f + 0.45f * _flow_value_noise(wx * 0.04f + time * 0.03f, wz * 0.04f);
	float eta = 0.0f;
	float rate = 0.0f;
	for (int t = 0; t < SHORE_TRAINS; t++) {
		float height = read(shore_height[t]);
		if (height <= 1e-4f) {
			continue;
		}
		const float phi = read(shore_phase[t]);
		const float th = phi - shore_omega[t] * time;
		const float r = _shore_wave_set(th, t);
		const bool staged = shore_stage[t].size() == n * n && shore_iribarren.size() == n * n;
		float stage_raw = staged ? read(shore_stage[t]) : 0.0f;
		_shore_per_wave(r, height, stage_raw);
		const float brk = Math::smoothstep(0.8f, 0.98f, height / MAX(BREAKER_INDEX * depth, 1e-3f));
		const float amp = 0.5f * height * vary * inside;
		float skew = 0.6f * brk;
		float drop_w = 0.0f;
		float front = 0.5f;
		if (staged) {
			const float xi = read(shore_iribarren) / Math::sqrt(MAX(r, 0.05f));
			const float plunging = Math::smoothstep(0.35f, 0.6f, xi) * (1.0f - Math::smoothstep(2.6f, 3.3f, xi)) * shore_wave_curl;
			const float stage = CLAMP((stage_raw - 0.95f) / 1.0f, 0.0f, 1.0f);
			const float throw_w = plunging * vary * Math::smoothstep(0.0f, 0.45f, stage) * (1.0f - Math::smoothstep(0.7f, 1.0f, stage));
			drop_w = plunging * vary * Math::smoothstep(0.3f, 0.75f, stage) * (1.0f - Math::smoothstep(0.8f, 1.0f, stage));
			skew = MIN(skew + 0.3f * throw_w, 0.92f);
			const float steep = plunging * vary * Math::smoothstep(0.0f, 0.3f, stage) * (1.0f - 0.5f * Math::smoothstep(0.8f, 1.0f, stage));
			front = Math::lerp(0.5f, float(CLAMP(Vector2(read(shore_grad_x[t]), read(shore_grad_z[t])).length() * 3.0f * amp / (float)Math::TAU, 0.02f, 0.5f)), CLAMP(steep, 0.0f, 1.0f));
		}
		float dps;
		const float ps = _shore_front_warp(th - skew * Math::cos(th), 1.0f - front, dps);
		const float sharp = 1.0f + 1.5f * brk;
		const float base = MAX(0.5f + 0.5f * Math::cos(ps), 0.0f);
		eta += amp * 2.0f * (Math::pow(base, sharp) - 1.0f / Math::sqrt(Math::PI * (sharp + 0.25f)));
		{
			const float pc = ps - Math::TAU * Math::floor((ps + Math::PI) / Math::TAU);
			const float q = (pc - 0.35f) / 0.35f;
			eta -= 1.6f * amp * drop_w * Math::exp(-q * q);
		}
		// d/dt of amp cos(th - skew cos th), th' = -omega.
		rate += amp * sharp * Math::pow(MAX(base, 1e-4f), sharp - 1.0f) * Math::sin(ps) * dps * (1.0f + skew * Math::sin(th)) * shore_omega[t];
	}
	if (r_rate != nullptr) {
		*r_rate = rate;
	}
	return eta;
}

// Plunging lips (docs/ideas/water.md "Step 5e"), after Thurey, Muller-Fischer, Schirm and Gross, Real-time
// Breaking Waves for Shallow Water Simulations (2007): the steep fronts are found as lines, and the lip is a sheet
// of particles launched from each line point, joined into a closed mesh of two offset layers. Here the fronts are
// the crests of the shore waves (where a train's phase, skewed as the material skews it, is a multiple of 2 pi)
// inside the plunging part of the surf zone, found by marching squares over the ripple grid every tick. A lip
// point launched tau seconds ago, seen from the crest, is ballistic: forward at the jet speed u relative to the
// crest, down by g tau^2 / 2, so each crest point carries the sheet's cross-section as a parabola out to where it
// lands on the water ahead. Spray follows Ihmsen, Akinci, Akinci and Teschner, Unified Spray, Foam and Bubbles
// for Particle-Based Fluids (2012): each piece of lip emits droplets in proportion to its kinetic energy times
// its wave-crest potential (the lip's edge, curvature times speed) and trapped-air potential (the impact), each
// mapped to 0..1 by their clamp Phi.

// Ihmsen et al. (2012), eq. 1.
static float _ihmsen_phi(float p_value, float p_min, float p_max) {
	return (MIN(p_value, p_max) - MIN(p_value, p_min)) / (p_max - p_min);
}

// +1 when a triangle (a, b, c) with (b - a) x (c - a) along its normal is front facing, as PlaneMesh's up faces.
static float _front_winding() {
	static float sign = 0.0f;
	if (sign == 0.0f) {
		Ref<PlaneMesh> ref_plane;
		ref_plane.instantiate();
		const Vector<Face3> faces = ref_plane->get_faces();
		sign = 1.0f;
		if (!faces.is_empty()) {
			const Face3 &f = faces[0];
			sign = (f.vertex[1] - f.vertex[0]).cross(f.vertex[2] - f.vertex[0]).y >= 0.0f ? 1.0f : -1.0f;
		}
	}
	return sign;
}

// The lips' material: the built-in water shader compiled with BREAKER_LIP and the surface material's
// parameters, so it shades like the water but never moves its vertices (the path tracer then reads the mesh
// directly instead of capturing it). A custom water_material draws the lips itself (vertex colour alpha 0).
String PhysXWaterSurface3D::_breaker_defines() const {
	return breaker_gpu_on ? String("#define BREAKER_LIP\n#define BREAKER_LIP_GPU\n") : String("#define BREAKER_LIP\n");
}

void PhysXWaterSurface3D::_make_breaker_material(const Ref<Shader> &p_shader) {
	breaker_material.instantiate();
	breaker_material->set_shader(p_shader);
	_copy_breaker_params();
}

// After every change of their shader: which uniforms it has left depends on what the sea holds as constants.
void PhysXWaterSurface3D::_copy_breaker_params() {
	List<PropertyInfo> uniforms;
	breaker_material->get_shader()->get_shader_uniform_list(&uniforms);
	breaker_params.clear();
	for (const PropertyInfo &pi : uniforms) {
		breaker_params.push_back(pi.name);
	}
	_breaker_material();
}

// Whether the lips' mesh, which must hold its surface by now, can be drawn without waiting for a compile.
bool PhysXWaterSurface3D::_breaker_ready() {
	if (breaker_material.is_valid() || !_water_shader_is_own() || !ShaderReplacement::is_wanted()) {
		return true;
	}
	if (breaker_first_use.replacement.is_null() && !_first_use_waits()) {
		_first_use_start(breaker_first_use);
		breaker_first_use.defines = _breaker_defines();
		_first_use_add(breaker_first_use, breaker_first_use.defines, breaker_mesh, true);
		breaker_first_use.replacement->start(callable_mp(this, &PhysXWaterSurface3D::_breaker_prepared));
	}
	return false;
}

void PhysXWaterSurface3D::_breaker_prepared() {
	const Ref<Shader> shader = water_shared_shader_add(breaker_first_use.replacement->get_shader(0));
	breaker_first_use.replacement.unref();
	// Made from another source than the water draws with by now: asked for again by the next lips.
	if (breaker_material.is_null() && _water_shader_is_own() && _first_use_fits(breaker_first_use) && breaker_first_use.defines == _breaker_defines()) {
		_make_breaker_material(shader);
	}
}

Ref<Material> PhysXWaterSurface3D::_breaker_material() {
	if (!_water_shader_is_own()) {
		return water_material;
	}
	if (breaker_material.is_null()) {
		_make_breaker_material(water_shared_shader(_breaker_defines() + _drawn_src()));
	}
	for (const StringName &name : breaker_params) {
		const Variant v = water_material->get_shader_parameter(name);
		if (v.get_type() != Variant::NIL && v != breaker_material->get_shader_parameter(name)) {
			breaker_material->set_shader_parameter(name, v);
		}
	}
	return breaker_material;
}

void PhysXWaterSurface3D::_hide_breakers() {
	if (breaker_instance != nullptr) {
		breaker_instance->set_visible(false);
	}
	if (breaker_spray != nullptr) {
		breaker_spray->set_emitting(false);
	}
	breaker_stat_points = 0;
	breaker_stat_vertices = 0;
	breaker_stat_triangles = 0;
	breaker_stat_spray_rate = 0.0f;
}

// Appends into a slice of a mesh array that a lip piece owns.
template <typename T>
struct _LipSlice {
	T *ptr = nullptr;
	int count = 0;
	_FORCE_INLINE_ void push_back(const T &p_value) { ptr[count++] = p_value; }
	_FORCE_INLINE_ const T &operator[](int p_index) const { return ptr[p_index]; }
};

// The lips' build, split so it can run on its own thread (physics/physx_3d/water/breakers_thread): _breakers_kick()
// reads what only the main thread may (the transform, the time) and starts _breakers_compute(), which fills
// breaker_job from the surface's grids and readbacks alone; _breakers_join() waits for it, and _breakers_apply()
// hands the mesh and the spray to the scene. Every place that rebuilds a grid the compute reads joins first, so the
// compute sees one tick's state, the same as it did on the physics thread.
void PhysXWaterSurface3D::_update_breakers() {
	_breakers_join();
	_breakers_apply();
	_breakers_kick();
	if (!breaker_thread_on) {
		_breakers_join();
		_breakers_apply();
	}
}

// The switches are read every frame, so a bench can time them against each other in one launch.
void PhysXWaterSurface3D::_breakers_read_settings() {
	const bool thread_on = bool(GLOBAL_GET("physics/physx_3d/water/breakers_thread"));
	if (!thread_on && breaker_thread.is_started()) {
		_breakers_stop_thread();
	}
	breaker_thread_on = thread_on;
	breaker_gpu_samples = CLAMP(int(GLOBAL_GET("physics/physx_3d/water/breakers_gpu_samples")), 2, 32);
	breaker_gpu_root = bool(GLOBAL_GET("physics/physx_3d/water/breakers_gpu_root"));
	breaker_gpu_splash = bool(GLOBAL_GET("physics/physx_3d/water/breakers_gpu_splash"));
	breaker_spacing = CLAMP(float(GLOBAL_GET("physics/physx_3d/water/breakers_crest_spacing")), 0.05f, 0.5f);
	const bool gpu_on = bool(GLOBAL_GET("physics/physx_3d/water/breakers_gpu"));
	if (gpu_on != breaker_gpu_on) {
		breaker_gpu_on = gpu_on;
		if (breaker_material.is_valid() && _water_shader_is_own()) {
			breaker_material->set_shader(water_shared_shader(_breaker_defines() + _drawn_src()));
			_copy_breaker_params();
		}
	}
}

void PhysXWaterSurface3D::_breakers_kick() {
	BreakerJob &j = breaker_job;
	j.time = (float)Math::fmod(water_time, 3600.0);
	j.to_local = get_global_transform().affine_inverse();
	// Read once here: the node's transform is not read from other threads.
	j.origin_y = get_global_position().y;
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	j.eye = cam != nullptr ? cam->get_global_position() : get_global_position();
	j.winding = _front_winding();
	j.enabled = shore_waves && shore_wave_curl > 0.0f && is_inside_tree() && !Engine::get_singleton()->is_editor_hint();
	_breakers_read_settings();
	j.gpu = breaker_gpu_on;
	j.slot_capacity = breaker_gpu_capacity;
	j.spacing = breaker_spacing;
	j.pending = true;
	if (!breaker_thread_on) {
		_breakers_compute();
		return;
	}
	if (!breaker_thread.is_started()) {
		breaker_thread_quit.clear();
		breaker_thread.start(&PhysXWaterSurface3D::_breakers_thread_main, this);
	}
	breaker_busy = true;
	breaker_go.post();
}

void PhysXWaterSurface3D::_breakers_thread_main(void *p_self) {
	PhysXWaterSurface3D *self = static_cast<PhysXWaterSurface3D *>(p_self);
	while (true) {
		self->breaker_go.wait();
		if (self->breaker_thread_quit.is_set()) {
			break;
		}
		self->_breakers_compute();
		self->breaker_done.post();
	}
}

void PhysXWaterSurface3D::_breakers_join() {
	if (breaker_busy) {
		breaker_done.wait();
		breaker_busy = false;
	}
}

void PhysXWaterSurface3D::_breakers_stop_thread() {
	_breakers_join();
	if (breaker_thread.is_started()) {
		breaker_thread_quit.set();
		breaker_go.post();
		breaker_thread.wait_to_finish();
	}
}

void PhysXWaterSurface3D::_breakers_compute() {
	BreakerJob &j = breaker_job;
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	j.hide = false;
	j.surface = RenderingServerTypes::SurfaceData();
	j.has_mesh = false;
	j.spray_points.clear();
	j.spray_dirs.clear();
	j.spray_weights.clear();
	j.spray_rate = 0.0f;
	j.spray_speed = 0.0f;
	j.points = 0;
	j.vertices = 0;
	j.triangles = 0;
	j.nearest = INFINITY;
	j.box = AABB();
	const int n = grid_resolution;
	bool ready = j.enabled && cell_depth.size() == n * n && shore_iribarren.size() == n * n;
	for (int t = 0; ready && t < SHORE_TRAINS; t++) {
		ready = shore_phase[t].size() == n * n && shore_height[t].size() == n * n && shore_stage[t].size() == n * n && shore_grad_x[t].size() == n * n && shore_grad_z[t].size() == n * n;
	}
	if (!ready) {
		j.hide = true;
		j.compute_ms = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000.0f;
		return;
	}
	const float g = 9.81f;
	const float time = j.time;
	const Vector2 dom = active_domain_size;
	const Transform3D &to_local = j.to_local;
	const Vector3 up(0, 1, 0);
	// Cross-section samples from the crest to the lip's edge; the ring runs out along the top and back underneath.
	constexpr int K = 8;
	constexpr int RING = 2 * (K + 1);
	// Crest spacing along the lip (m): physics/physx_3d/water/breakers_crest_spacing.
	const float spacing = j.spacing;
	// Droplets per second per metre of lip at full potential (Ihmsen's k_wc and k_ta).
	const float k_wave_crest = 60.0f;
	const float k_trapped_air = 220.0f;

	auto plunge_of = [&](float p_xi) {
		return Math::smoothstep(0.35f, 0.6f, p_xi) * (1.0f - Math::smoothstep(2.6f, 3.3f, p_xi)) * shore_wave_curl;
	};
	auto vary_at = [&](float p_wx, float p_wz) {
		return 0.55f + 0.45f * _flow_value_noise(p_wx * 0.04f + time * 0.03f, p_wz * 0.04f);
	};
	auto sample = [&](const Vector<float> &p_grid, const Vector2 &p_rel) {
		return _bilinear_sample(p_grid, n, dom, p_rel.x, p_rel.y);
	};

	// Each piece of crest builds its own rings straight into its own slice of the mesh arrays; the spray is joined
	// in order after.
	struct LipOut {
		_LipSlice<Vector3> verts;
		_LipSlice<Vector3> normals;
		_LipSlice<float> tangents;
		_LipSlice<Color> colors;
		_LipSlice<Vector2> uvs;
		_LipSlice<int32_t> indices;
		LocalVector<Vector3> spray_points;
		LocalVector<Vector3> spray_dirs;
		LocalVector<float> spray_weights;
		LocalVector<float> spray_speeds;
		int crest_points = 0;
		float *rings = nullptr; // breakers_gpu: this piece's ring records (16 floats each), in place of the mesh
	};
	struct LipSegment {
		int t = 0;
		Vector2 a;
		Vector2 b;
		int pieces = 1;
		float piece = 0.0f;
		int first_vertex = 0;
		int first_index = 0;
		int first_slot = 0; // breakers_gpu
	};
	LocalVector<LipSegment> segments;
	int vert_count = 0;
	int index_count = 0;
	int slot_count = 0;
	const bool gpu = j.gpu;
	const float winding = j.winding;
	const float origin_y = j.origin_y;
	// Where the rings stand (their crests) and the highest of their waves: what is drawn stays within a few heights.
	AABB crests;
	bool crests_any = false;
	float highest = 0.0f;

	// This wave's height, stage and surf similarity at grid-relative p for train t (the material's
	// shore_per_wave()): each wave breaks at its own place.
	// The grids are all n x n over the same square (checked above): a point's cell lookup serves every one of them.
	auto cell_at = [&](const Vector2 &p_rel) {
		return _bilinear_cell(n, dom, p_rel.x, p_rel.y, false);
	};
	auto wave_at = [&](int p_t, const _BilinearCell &p_cell, float &r_height, float &r_stage, float &r_xi) {
		const float r = _shore_wave_set(_bilinear_read(shore_phase[p_t].ptr(), p_cell) - shore_omega[p_t] * time, p_t);
		r_height = _bilinear_read(shore_height[p_t].ptr(), p_cell);
		r_stage = _bilinear_read(shore_stage[p_t].ptr(), p_cell);
		_shore_per_wave(r, r_height, r_stage);
		r_xi = _bilinear_read(shore_iribarren.ptr(), p_cell) / Math::sqrt(MAX(r, 0.05f));
	};
	// How much lip there is at grid-relative p for train t (add_ring's own measure), without the surface.
	auto alive_at = [&](int p_t, const Vector2 &p_rel) {
		const float inside = 1.0f - Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(p_rel.x / dom.x), Math::abs(p_rel.y / dom.y))));
		float height, stage, xi_w;
		wave_at(p_t, cell_at(p_rel), height, stage, xi_w);
		const float s = CLAMP(stage - 0.95f, 0.0f, 1.0f);
		const float w = plunge_of(xi_w) * vary_at(p_rel.x + grid_center.x, p_rel.y + grid_center.y) * inside;
		return w * Math::smoothstep(0.0f, 0.45f, s) * (1.0f - Math::smoothstep(0.75f, 1.0f, s));
	};
	// One cross-section at grid-relative p for train t, appended as a ring of RING vertices. Returns the outer
	// sheet's direction of travel at the crest (for the winding) in r_dir and its tangent there in r_tangent.
	auto add_ring = [&](LipOut &o, int p_t, const Vector2 &p_rel, float p_piece, Vector3 &r_dir, Vector3 &r_tangent) {
		const float wx = p_rel.x + grid_center.x;
		const float wz = p_rel.y + grid_center.y;
		const _BilinearCell cell = cell_at(p_rel);
		float height, stage, xi_w;
		wave_at(p_t, cell, height, stage, xi_w);
		const float inside = 1.0f - Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(p_rel.x / dom.x), Math::abs(p_rel.y / dom.y))));
		const float vary = vary_at(wx, wz);
		const float s = CLAMP(stage - 0.95f, 0.0f, 1.0f);
		Vector2 gv(_bilinear_read(shore_grad_x[p_t].ptr(), cell), _bilinear_read(shore_grad_z[p_t].ptr(), cell));
		const float k = gv.length();
		const float w = plunge_of(xi_w) * vary * inside;
		const float grow = Math::smoothstep(0.0f, 0.45f, s);
		const float sink = Math::smoothstep(0.5f, 0.85f, s);
		const float alive = w * grow * (1.0f - Math::smoothstep(0.75f, 1.0f, s));
		const Vector3 dir = k > 1e-5f ? Vector3(gv.x / k, 0, gv.y / k) : Vector3(1, 0, 0);
		r_dir = dir;
		r_tangent = dir;
		const float crest_y = _sample_height_at(Vector3(wx, 0.0f, wz), ObjectID(), origin_y);
		const Vector3 crest(wx, Math::is_finite(crest_y) ? crest_y : origin_y + _level(), wz);
		const Vector3 crest_local = to_local.xform(crest);
		if (crests_any) {
			crests.expand_to(crest);
		} else {
			crests = AABB(crest, Vector3());
			crests_any = true;
		}
		highest = MAX(highest, height);
		j.nearest = MIN(j.nearest, (float)j.eye.distance_to(crest));
		const Vector3 up_local = to_local.basis.xform(up).normalized();
		// Tangents along the crest: the path tracer's hit rebuilds the vertex frame from normal and tangent.
		const Vector3 along_local = to_local.basis.xform(up.cross(dir)).normalized();
		auto push_normal = [&](const Vector3 &p_n) {
			o.normals.push_back(p_n);
			Vector3 t = along_local - p_n * p_n.dot(along_local);
			t = t.length_squared() > 1e-8f ? t.normalized() : p_n.get_any_perpendicular();
			o.tangents.push_back(t.x);
			o.tangents.push_back(t.y);
			o.tangents.push_back(t.z);
			o.tangents.push_back(1.0f);
		};
		const Color white_none(0, 0, 0, 0);
		const float hc = height * vary * inside; // crest to trough
		if (alive < 0.02f || hc < 0.05f || k <= 1e-5f || !Math::is_finite(crest_y)) {
			// Nothing thrown here: the ring shrinks to the crest, so the sheet tapers off.
			if (o.rings != nullptr) {
				float *rec = o.rings;
				o.rings += 16;
				rec[0] = (float)crest.x;
				rec[1] = (float)crest.y;
				rec[2] = (float)crest.z;
				rec[3] = 0.0f;
				rec[4] = (float)dir.x;
				rec[5] = (float)dir.z;
				for (int q = 6; q < 16; q++) {
					rec[q] = 0.0f;
				}
				return;
			}
			for (int r = 0; r < RING; r++) {
				o.verts.push_back(crest_local);
				push_normal(up_local);
				o.colors.push_back(white_none);
				o.uvs.push_back(Vector2());
			}
			return;
		}
		o.crest_points++;
		// The throw: a tube up to about twice as long as it is high at full curl (the vortex shapes surveyed at
		// surf breaks, Mead and Black 2001), and at most half a radian of phase. The lip lands on the water that
		// far ahead: its drop sets the flight time, and the throw the jet speed relative to the crest.
		const float throw_len = w * MIN(0.5f / k, 2.0f * hc);
		const Vector3 land_guess = crest + dir * throw_len;
		float land_y = _sample_height_at(land_guess, ObjectID(), origin_y);
		if (!Math::is_finite(land_y)) {
			land_y = crest.y - hc;
		}
		const float drop = CLAMP(crest.y - land_y, 0.25f * hc, 1.5f * hc);
		const float tau_hit = Math::sqrt(2.0f * drop / g);
		const float u = throw_len / tau_hit; // jet speed relative to the crest
		const float tau_max = tau_hit * grow;
		const bool landed = grow > 0.98f;
		const Vector3 land_point = crest + dir * throw_len - up * drop;
		const float land_tau = tau_hit;
		const float thick = 0.15f * hc * (1.0f - sink) * MIN(2.0f * alive, 1.0f);
		const float c_phase = shore_omega[p_t] / k;
		// The material's face: its front takes 3 amp k / 2 pi of the period (shore_wave), sharpened by q.
		const float face_w = MAX((float)Math::TAU * CLAMP(k * 1.5f * hc / (float)Math::TAU, 0.02f, 0.5f) / k, 0.05f);
		const float face_q = 1.0f + 1.5f * Math::smoothstep(0.8f, 0.98f, height / MAX(BREAKER_INDEX * MAX(_bilinear_read(cell_depth.ptr(), cell), 0.0f), 1e-3f));
		Vector3 outer[K + 1];
		Vector3 nrm[K + 1];
		float th[K + 1];
		float white[K + 1];
		float face_at[K + 1];
		for (int j = 0; j <= K; j++) {
			const float f = float(j) / K;
			const float tau = tau_max * f;
			// At least 2 cm: thinner, the underside meets the outside and a ray picks either (the coplanar
			// back faces showed as dark quads under path tracing).
			th[j] = MAX(thick * (1.0f - 0.75f * f), 0.02f);
			// Clear green water at the root, aerated white toward the edge and once it has landed.
			white[j] = CLAMP(0.05f + 0.75f * f * f * f * grow + sink, 0.0f, 1.0f);
			nrm[j] = (dir * (g * tau) + up * u).normalized();
			// After landing the sheet sinks into the bore it has become.
			outer[j] = crest + dir * (u * tau) - up * (0.5f * g * tau * tau + sink * 0.8f * hc * f);
			// The sheet never cuts into the face below it: where the face (the warped profile the material
			// draws, crest_y - hc (1 - ((1 + cos(pi x / w)) / 2)^q) over the front width w) is still higher,
			// the lip rides it, a little clear, and peels off where the face falls away. Two crossing water
			// surfaces would show through each other in triangle-sized patches.
			{
				const float x = u * tau;
				const float ph = MIN(x / face_w, 1.0f) * (float)Math::PI;
				const float face_y = crest.y - hc * (1.0f - Math::pow(0.5f + 0.5f * Math::cos(ph), face_q));
				outer[j].y = MAX(outer[j].y, face_y + th[j] + 0.03f);
				face_at[j] = face_y;
			}
		}
		if (o.rings != nullptr) {
			// The ring's record: what the lip shader needs to rebuild this cross-section at any sample count.
			float *rec = o.rings;
			o.rings += 16;
			// The splash-up once the jet has landed (breakers_gpu_splash): the time since it touched down, from the
			// stage at the CPU's own rate (the lip's flight tau_hit spans the 0.45 of stage it grows over), and its
			// sheet's thickness, which lasts the droplet region's 0.29-0.40 of a wave period (Erinin et al. 2023).
			float splash_age = -1.0f;
			float splash_th = 0.0f;
			if (landed) {
				splash_age = (s - 0.45f) / 0.45f * tau_hit;
				const float period = (float)Math::TAU / MAX(shore_omega[p_t], 1e-3f);
				splash_th = 0.15f * hc * MIN(2.0f * w, 1.0f) * inside * (1.0f - Math::smoothstep(0.29f * period, 0.40f * period, splash_age));
			}
			const float vals[16] = { (float)crest.x, (float)crest.y, (float)crest.z, 1.0f + MIN(c_phase, 50.0f), (float)dir.x, (float)dir.z, u, tau_max, hc, sink, thick, grow, face_w, face_q, splash_age, splash_th };
			memcpy(rec, vals, sizeof(vals));
		}
		for (int j = 0; o.rings == nullptr && j <= K; j++) {
			o.verts.push_back(to_local.xform(outer[j]));
			push_normal(to_local.basis.xform(nrm[j]).normalized());
			o.colors.push_back(Color(white[j], 0, 0, 0));
			o.uvs.push_back(Vector2(white[j], th[j]));
		}
		for (int j = K; o.rings == nullptr && j >= 0; j--) {
			Vector3 inner = outer[j] - nrm[j] * th[j];
			inner.y = MAX(inner.y, face_at[j] + 0.01f); // the underside stays clear of the face too
			o.verts.push_back(to_local.xform(inner));
			push_normal(to_local.basis.xform(-nrm[j]).normalized());
			o.colors.push_back(Color(white[j], 0, 0, 0));
			o.uvs.push_back(Vector2(white[j], th[j]));
		}
		// Spray (Ihmsen et al. 2012): kinetic energy per unit mass of the lip, times the wave-crest potential at
		// its edge (curvature 1 / thickness times its speed) and the trapped-air potential where it lands.
		if (!shore_spray || sink > 0.6f) {
			return;
		}
		const float v_abs = c_phase + u;
		const float i_k = _ihmsen_phi(0.5f * v_abs * v_abs, 2.0f, 30.0f);
		const float tip_thick = MAX(th[K], 0.02f);
		const float i_wc = _ihmsen_phi(u / tip_thick, 5.0f, 60.0f) * (landed ? 0.0f : 1.0f);
		const float v_impact = landed ? Math::sqrt(u * u + g * land_tau * g * land_tau) : 0.0f;
		const float i_ta = _ihmsen_phi(v_impact, 1.0f, 6.0f);
		const float edge_rate = i_k * k_wave_crest * i_wc * alive * p_piece;
		const float land_rate = i_k * k_trapped_air * i_ta * alive * p_piece;
		if (edge_rate > 1e-3f) {
			// Off the lip's edge, along its jet (absolute: the crest's own speed plus the throw).
			const Vector3 v = dir * v_abs - up * (g * tau_max);
			o.spray_points.push_back(to_local.xform(outer[K]));
			o.spray_dirs.push_back(to_local.basis.xform(v.normalized()));
			o.spray_weights.push_back(edge_rate);
			o.spray_speeds.push_back(edge_rate * 0.35f * v.length());
		}
		if (land_rate > 1e-3f) {
			// Thrown up and forward where it lands.
			const Vector3 v = (dir * 0.6f + up).normalized();
			o.spray_points.push_back(to_local.xform(land_point));
			o.spray_dirs.push_back(to_local.basis.xform(v));
			o.spray_weights.push_back(land_rate);
			o.spray_speeds.push_back(land_rate * 0.6f * v_impact);
		}
	};

	// A node can only break where its stage can pass 0.95: below the stage the wave groups can lift it to (the group
	// factor r of _shore_wave_set() lies between lerp(1, 0, groups) and lerp(1, sqrt(5), groups)), or with no
	// height, it is still; such nodes are filled only when a breaking neighbour's crest needs them (level_at()).
	// Most of the grid is open water far from breaking, so most of it is skipped; the nodes filled are the same.
	// Height and stage change only with a bake, so the nodes that can break are listed once per bake: a train (or a
	// whole lake) with none costs nothing a frame, and the rest walk only their list and the cells beside it.
	const float r_max = MAX(Math::lerp(1.0f, 2.2360680f, shore_wave_groups), Math::lerp(1.0f, 0.0f, shore_wave_groups)) * 1.001f;
	const float r_min = MIN(Math::lerp(1.0f, 2.2360680f, shore_wave_groups), Math::lerp(1.0f, 0.0f, shore_wave_groups)) * 0.999f;
	static_assert(SHORE_TRAINS == 2, "breaker_candidates holds one list per train");
	if (breaker_candidates_serial != shore_bake_serial || breaker_candidates_groups != shore_wave_groups || breaker_candidates_n != n) {
		breaker_candidates_serial = shore_bake_serial;
		breaker_candidates_groups = shore_wave_groups;
		breaker_candidates_n = n;
		for (int t = 0; t < SHORE_TRAINS; t++) {
			breaker_candidates[t].clear();
			const float *hh = shore_height[t].ptr();
			const float *st = shore_stage[t].ptr();
			const float *xb = shore_iribarren.ptr();
			for (int i = 0; i < n * n; i++) {
				// A node is active only while its stage, r st, lies in (0.95, 1.95) (s strictly between 0 and 1); a
				// stage past 2.99 is left as it is by the groups (and is past the lip), and a stage that even the
				// lowest group factor lifts to 1.95 or more has always landed. Such nodes are filled when a
				// neighbour's crest needs them (level_at()), as before.
				if (hh[i] <= 1e-3f || st[i] >= 2.99f || st[i] * r_max < 0.95f || st[i] * r_min >= 1.95f) {
					continue;
				}
				// Nor does a node plunge whose surf similarity, xi / sqrt(r), stays at or below 0.35 or at or above
				// 3.3 for every group factor (plunge_of() is 0 there).
				const float xi_hi = r_min > 0.0f ? xb[i] / Math::sqrt(r_min) : Math::INF;
				const float xi_lo = xb[i] / Math::sqrt(r_max);
				if (xi_hi <= 0.35f || xi_lo >= 3.3f) {
					continue;
				}
				breaker_candidates[t].push_back(i);
			}
		}
	}
	bool any_candidates = false;
	for (int t = 0; t < SHORE_TRAINS; t++) {
		any_candidates = any_candidates || (shore_omega[t] > 0.0f && !breaker_candidates[t].is_empty());
	}
	if (!any_candidates) {
		j.hide = true;
		j.compute_ms = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000.0f;
		return;
	}

	LocalVector<float> &level = breaker_scratch.level;
	LocalVector<uint8_t> &active = breaker_scratch.active;
	LocalVector<uint8_t> &known = breaker_scratch.known;
	LocalVector<uint8_t> &filled = breaker_scratch.filled;
	LocalVector<float> &node_height = breaker_scratch.node_height;
	LocalVector<float> &node_stage = breaker_scratch.node_stage;
	LocalVector<float> &node_xi = breaker_scratch.node_xi;
	LocalVector<int> &cells = breaker_scratch.cells;
	LocalVector<uint8_t> &cell_listed = breaker_scratch.cell_listed;
	cell_listed.resize(n * n);
	node_height.resize(n * n);
	node_stage.resize(n * n);
	node_xi.resize(n * n);
	level.resize(n * n);
	active.resize(n * n);
	known.resize(n * n);
	filled.resize(n * n);
	for (int t = 0; t < SHORE_TRAINS; t++) {
		const float om = shore_omega[t];
		if (om <= 0.0f) {
			continue;
		}
		const float *ph = shore_phase[t].ptr();
		const float *hh = shore_height[t].ptr();
		const float *st = shore_stage[t].ptr();
		const float *xi = shore_iribarren.ptr();
		const float *dp = cell_depth.ptr();
		// This wave's height, stage and surf similarity at node i (each wave breaks at its own place).
		auto node_fill = [&](int i) {
			const float r = hh[i] > 1e-3f ? _shore_wave_set(ph[i] - om * time, t) : 1.0f;
			float h_w = hh[i];
			float st_w = st[i];
			_shore_per_wave(r, h_w, st_w);
			node_height[i] = h_w;
			node_stage[i] = st_w;
			node_xi[i] = xi[i] / Math::sqrt(MAX(r, 0.05f));
			filled[i] = 1;
		};
		if (breaker_candidates[t].is_empty()) {
			continue;
		}
		memset(known.ptr(), 0, n * n);
		memset(active.ptr(), 0, n * n);
		memset(filled.ptr(), 0, n * n);
		bool any = false;
		for (const int i : breaker_candidates[t]) {
			node_fill(i);
			const float s = CLAMP(node_stage[i] - 0.95f, 0.0f, 1.0f);
			const float w = plunge_of(node_xi[i]);
			active[i] = (node_height[i] > 1e-3f && s > 0.0f && s < 1.0f && w > 0.01f) ? 1 : 0;
			any = any || active[i];
		}
		if (!any) {
			continue;
		}
		// The cells with an active corner, in the grid's order (z, then x), as the full walk visited them.
		cells.clear();
		memset(cell_listed.ptr(), 0, n * n);
		for (const int i : breaker_candidates[t]) {
			if (!active[i]) {
				continue;
			}
			const int x = i % n;
			const int z = i / n;
			for (int dz = -1; dz <= 0; dz++) {
				for (int dx = -1; dx <= 0; dx++) {
					const int cx = x + dx;
					const int cz = z + dz;
					if (cx < 0 || cz < 0 || cx + 1 >= n || cz + 1 >= n || cell_listed[cz * n + cx]) {
						continue;
					}
					cell_listed[cz * n + cx] = 1;
					cells.push_back(cz * n + cx);
				}
			}
		}
		cells.sort();
		// The crest as the material places it (th - skew cos(th) at the warp's crest), only at the nodes of
		// cells that hold a breaking crest.
		auto level_at = [&](int i) {
			if (known[i]) {
				return level[i];
			}
			known[i] = 1;
			if (!filled[i]) {
				node_fill(i);
			}
			{
				const int x = i % n;
				const int z = i / n;
				const float s = CLAMP(node_stage[i] - 0.95f, 0.0f, 1.0f);
				const float w = plunge_of(node_xi[i]);
				const float wx = ((x + 0.5f) / n - 0.5f) * dom.x + grid_center.x;
				const float wz = ((z + 0.5f) / n - 0.5f) * dom.y + grid_center.y;
				const float vary = vary_at(wx, wz);
				const float brk = Math::smoothstep(0.8f, 0.98f, node_height[i] / MAX(BREAKER_INDEX * MAX(dp[i], 0.0f), 1e-3f));
				const float throw_w = w * vary * Math::smoothstep(0.0f, 0.45f, s) * (1.0f - Math::smoothstep(0.7f, 1.0f, s));
				const float skew = MIN(0.6f * brk + 0.3f * throw_w, 0.92f);
				const float theta = ph[i] - om * time;
				// The front warp puts the crest at u = pi (2 b - 1), b the back fraction.
				const float steep = w * vary * Math::smoothstep(0.0f, 0.3f, s) * (1.0f - 0.5f * Math::smoothstep(0.8f, 1.0f, s));
				const float kk = Vector2(shore_grad_x[t][i], shore_grad_z[t][i]).length();
				const float amp = 0.5f * node_height[i] * vary;
				const float front = Math::lerp(0.5f, CLAMP(kk * 3.0f * amp / (float)Math::TAU, 0.02f, 0.5f), CLAMP(steep, 0.0f, 1.0f));
				level[i] = theta - skew * Math::cos(theta) - (float)Math::PI * (1.0f - 2.0f * front);
			}
			return level[i];
		};
		for (const int cell_index : cells) {
			{
				const int x = cell_index % n;
				const int z = cell_index / n;
				const int c[4] = { z * n + x, z * n + x + 1, (z + 1) * n + x + 1, (z + 1) * n + x };
				if (hh[c[0]] <= 1e-4f || hh[c[1]] <= 1e-4f || hh[c[2]] <= 1e-4f || hh[c[3]] <= 1e-4f) {
					continue; // the waterline: no phase across it
				}
				const Vector2 corner[4] = {
					Vector2(((x + 0.5f) / n - 0.5f) * dom.x, ((z + 0.5f) / n - 0.5f) * dom.y),
					Vector2(((x + 1.5f) / n - 0.5f) * dom.x, ((z + 0.5f) / n - 0.5f) * dom.y),
					Vector2(((x + 1.5f) / n - 0.5f) * dom.x, ((z + 1.5f) / n - 0.5f) * dom.y),
					Vector2(((x + 0.5f) / n - 0.5f) * dom.x, ((z + 1.5f) / n - 0.5f) * dom.y),
				};
				const float lv[4] = { level_at(c[0]), level_at(c[1]), level_at(c[2]), level_at(c[3]) };
				float lo = lv[0], hi = lv[0];
				for (int q = 1; q < 4; q++) {
					lo = MIN(lo, lv[q]);
					hi = MAX(hi, lv[q]);
				}
				const int m0 = (int)Math::ceil(lo / Math::TAU);
				const int m1 = (int)Math::floor(hi / Math::TAU);
				for (int m = m0; m <= m1; m++) {
					const float target = Math::TAU * m;
					Vector2 cross_pts[4];
					int count = 0;
					for (int e = 0; e < 4; e++) {
						const float fa = lv[e] - target;
						const float fb = lv[(e + 1) & 3] - target;
						if ((fa < 0.0f) != (fb < 0.0f)) {
							const float a = fa / (fa - fb);
							cross_pts[count++] = corner[e].lerp(corner[(e + 1) & 3], a);
						}
					}
					for (int pair = 0; pair + 1 < count; pair += 2) {
						// Every piece runs the same way along its crest (crest x travel direction points up),
						// so one winding makes the outside of the sheet face out everywhere.
						Vector2 a = cross_pts[pair];
						Vector2 b = cross_pts[pair + 1];
						{
							const Vector2 mid = (a + b) * 0.5f;
							const Vector2 gm(sample(shore_grad_x[t], mid), sample(shore_grad_z[t], mid));
							if ((b - a).cross(gm) > 0.0f) {
								SWAP(a, b);
							}
						}
						const float len = a.distance_to(b);
						if (len < 1e-4f) {
							continue;
						}
						const int pieces = MAX(1, (int)Math::ceil(len / spacing));
						bool alive_any = false;
						for (int sidx = 0; sidx <= pieces && !alive_any; sidx++) {
							alive_any = alive_at(t, a.lerp(b, float(sidx) / pieces)) >= 0.02f;
						}
						if (!alive_any) {
							continue;
						}
						segments.push_back({ t, a, b, pieces, len / pieces, vert_count, index_count, slot_count });
						vert_count += (pieces + 1) * RING;
						index_count += pieces * RING * 6;
						slot_count += pieces + 2; // its rings, then an empty slot that parts it from the next piece
					}
				}
			}
		}
	}

	PackedVector3Array &verts = breaker_scratch.verts;
	PackedVector3Array &normals = breaker_scratch.normals;
	PackedFloat32Array &tangents = breaker_scratch.tangents;
	PackedColorArray &colors = breaker_scratch.colors;
	PackedVector2Array &uvs = breaker_scratch.uvs;
	PackedInt32Array &indices = breaker_scratch.indices;
	verts.resize(gpu ? 0 : vert_count);
	normals.resize(gpu ? 0 : vert_count);
	tangents.resize(gpu ? 0 : vert_count * 4);
	colors.resize(gpu ? 0 : vert_count);
	uvs.resize(gpu ? 0 : vert_count);
	indices.resize(gpu ? 0 : index_count);
	if (gpu) {
		// Every slot starts empty (a NaN ring in the shader); the pieces fill theirs. Up to the slots the mesh has, so
		// last tick's rings past this tick's end are emptied too.
		j.slots = slot_count;
		j.rings.resize(MAX(slot_count, j.slot_capacity) * 16);
		float *w = j.rings.ptrw();
		for (int q = 0; q < j.rings.size(); q += 16) {
			memset(w + q, 0, 16 * sizeof(float));
			w[q + 3] = -1.0f;
		}
	}
	LocalVector<LipOut> outs;
	outs.resize(segments.size());
	{
		Vector3 *wv = verts.ptrw();
		Vector3 *wn = normals.ptrw();
		float *wt = tangents.ptrw();
		Color *wc = colors.ptrw();
		Vector2 *wu = uvs.ptrw();
		int32_t *wi = indices.ptrw();
		auto build_segment = [&](uint32_t p_index) {
			const LipSegment &seg = segments[p_index];
			LipOut &o = outs[p_index];
			if (gpu) {
				o.rings = j.rings.ptrw() + seg.first_slot * 16;
				Vector3 dir, tangent;
				for (int sidx = 0; sidx <= seg.pieces; sidx++) {
					add_ring(o, seg.t, seg.a.lerp(seg.b, float(sidx) / seg.pieces), seg.piece, dir, tangent);
				}
				return;
			}
			const int vb = seg.first_vertex;
			o.verts.ptr = wv + vb;
			o.normals.ptr = wn + vb;
			o.tangents.ptr = wt + vb * 4;
			o.colors.ptr = wc + vb;
			o.uvs.ptr = wu + vb;
			o.indices.ptr = wi + seg.first_index;
			Vector3 dir, tangent;
			for (int sidx = 0; sidx <= seg.pieces; sidx++) {
				add_ring(o, seg.t, seg.a.lerp(seg.b, float(sidx) / seg.pieces), seg.piece, dir, tangent);
			}
			// Each triangle is wound so its face agrees with the sheet's normals: the outside of the closed sheet
			// faces out (the path tracer enters the water through front faces, and turns a shading normal that
			// disagrees with its face around, which showed as dark quads). Where a sheet folds over the face below, a
			// fixed winding per piece is not enough.
			auto tri = [&](int p_a, int p_b, int p_c) {
				const Vector3 fn = (o.verts[p_b] - o.verts[p_a]).cross(o.verts[p_c] - o.verts[p_a]);
				const Vector3 vn = o.normals[p_a] + o.normals[p_b] + o.normals[p_c];
				const bool flip = (fn.dot(vn) < 0.0f) == (winding > 0.0f);
				o.indices.push_back(vb + p_a);
				o.indices.push_back(vb + (flip ? p_c : p_b));
				o.indices.push_back(vb + (flip ? p_b : p_c));
			};
			for (int sidx = 0; sidx < seg.pieces; sidx++) {
				const int r0 = sidx * RING;
				const int r1 = r0 + RING;
				for (int r = 0; r < RING; r++) {
					const int rn = (r + 1) % RING;
					const int qa = r0 + r, qb = r1 + r, qc = r1 + rn, qd = r0 + rn;
					tri(qa, qb, qc);
					tri(qa, qc, qd);
				}
			}
		};
		// On this thread: the pieces take 2-4 ms in all on a busy valley (cloud, 15-26 pieces), but a worker group
		// waited for here queued behind the pool's long jobs and the tick stalled 95-160 ms every few seconds.
		for (uint32_t i = 0; i < segments.size(); i++) {
			build_segment(i);
		}
	}
	// The spray, joined in order.
	LocalVector<Vector3> &spray_points = j.spray_points;
	LocalVector<Vector3> &spray_dirs = j.spray_dirs;
	LocalVector<float> &spray_weights = j.spray_weights;
	float spray_rate = 0.0f;
	float spray_speed_sum = 0.0f;
	int crest_points = 0;
	for (const LipOut &o : outs) {
		crest_points += o.crest_points;
		for (uint32_t i = 0; i < o.spray_points.size(); i++) {
			spray_points.push_back(o.spray_points[i]);
			spray_dirs.push_back(o.spray_dirs[i]);
			spray_weights.push_back(o.spray_weights[i]);
			spray_rate += o.spray_weights[i];
			spray_speed_sum += o.spray_speeds[i];
		}
	}
	// The mesh in the renderer's own layout, packed here (RenderingServer::mesh_create_surface_data_from_arrays() is
	// what ArrayMesh::add_surface_from_arrays() runs on the caller's thread), so the main thread only hands it over.
	if (!gpu && !indices.is_empty() && crest_points > 0) {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = verts;
		arrays[Mesh::ARRAY_NORMAL] = normals;
		arrays[Mesh::ARRAY_TANGENT] = tangents;
		arrays[Mesh::ARRAY_COLOR] = colors;
		arrays[Mesh::ARRAY_TEX_UV] = uvs;
		arrays[Mesh::ARRAY_INDEX] = indices;
		j.has_mesh = RenderingServer::get_singleton()->mesh_create_surface_data_from_arrays(&j.surface, RSE::PRIMITIVE_TRIANGLES, arrays) == OK;
	}
	j.points = crest_points;
	// The jet lands at most two heights ahead of its crest and its splash-up under two and a half more (add_ring(), the
	// lip shader); the 2 m are for a root moved onto the surface as drawn (breakers_gpu_root).
	j.box = to_local.xform(crests.grow(5.0f * highest + 2.0f));
	j.vertices = crest_points > 0 ? (gpu ? vert_count : verts.size()) : 0;
	j.triangles = crest_points > 0 ? (gpu ? index_count / 3 : indices.size() / 3) : 0;
	j.spray_rate = spray_rate;
	j.spray_speed = spray_rate > 0.0f ? spray_speed_sum / spray_rate : 0.0f;
	j.compute_ms = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000.0f;
}

void PhysXWaterSurface3D::_breakers_apply() {
	BreakerJob &j = breaker_job;
	if (!j.pending) {
		return;
	}
	j.pending = false;
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	if (j.hide) {
		_hide_breakers();
		breaker_stat_ms = j.compute_ms;
		return;
	}
	if (breaker_instance == nullptr) {
		breaker_instance = memnew(MeshInstance3D);
		breaker_instance->set_name("BreakerLips");
		breaker_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		add_child(breaker_instance, false, INTERNAL_MODE_BACK);
		breaker_mesh.instantiate();
		breaker_instance->set_mesh(breaker_mesh);
	}
	if (j.gpu) {
		_breakers_apply_gpu(j.points > 0);
	} else {
		if (breaker_gpu_capacity > 0) {
			breaker_gpu_capacity = 0; // (the switch went off: the CPU's mesh takes over)
			breaker_instance->set_custom_aabb(AABB());
		}
		breaker_mesh->clear_surfaces();
		if (j.has_mesh) {
			const RenderingServerTypes::SurfaceData &sd = j.surface;
			breaker_mesh->add_surface(sd.format, Mesh::PrimitiveType(sd.primitive), sd.vertex_data, sd.attribute_data, sd.skin_data, sd.vertex_count, sd.index_data, sd.index_count, sd.aabb, sd.blend_shape_data, sd.bone_aabbs, sd.lods, sd.uv_scale);
			const bool ready = _breaker_ready();
			if (ready) {
				const Ref<Material> mat = _breaker_material();
				if (breaker_instance->get_material_override() != mat) {
					breaker_instance->set_material_override(mat);
				}
			}
			breaker_instance->set_visible(ready);
		} else {
			breaker_instance->set_visible(false);
		}
	}
	breaker_stat_points = j.points;
	breaker_nearest = j.nearest;
	breaker_nearest_from = j.eye;
	breaker_stat_vertices = j.vertices;
	breaker_stat_triangles = j.triangles;
	breaker_stat_spray_rate = j.spray_rate;
	_update_breaker_spray(j.spray_points, j.spray_dirs, j.spray_weights, j.spray_rate, j.spray_speed);
	j.surface = RenderingServerTypes::SurfaceData(); // (the mesh holds its own copy)
	breaker_stat_ms = j.compute_ms + (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000.0f;
}

// breakers_gpu: the lips' mesh is ring slots the lip shader shapes from lip_rings_tex (one record per ring); it is
// rebuilt only when the slots run out (doubling), and the records are the only thing uploaded a tick.
void PhysXWaterSurface3D::_breakers_apply_gpu(bool p_visible) {
	BreakerJob &j = breaker_job;
	const int samples = breaker_gpu_samples;
	if (j.slots > breaker_gpu_capacity || samples != breaker_gpu_mesh_samples || breaker_gpu_splash != breaker_gpu_mesh_splash) {
		int cap = MAX(breaker_gpu_capacity, 1024);
		while (cap < j.slots) {
			cap *= 2;
		}
		// A slot is the lip's tube of 2 (samples + 1) vertices, then (breakers_gpu_splash) the splash-up's as many.
		const int tube = 2 * (samples + 1);
		const int tubes = breaker_gpu_splash ? 2 : 1;
		const int ring = tube * tubes;
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedVector2Array uv2;
		PackedInt32Array indices;
		verts.resize(cap * ring);
		normals.resize(cap * ring);
		uv2.resize(cap * ring);
		Vector3 *wv = verts.ptrw();
		Vector3 *wn = normals.ptrw();
		Vector2 *wu = uv2.ptrw();
		for (int sl = 0; sl < cap; sl++) {
			for (int r = 0; r < ring; r++) {
				wv[sl * ring + r] = Vector3();
				wn[sl * ring + r] = Vector3(0, 1, 0);
				wu[sl * ring + r] = Vector2(sl, r);
			}
		}
		// Quads between each slot and the next (an empty slot between two pieces drops the quads that would join
		// them). Wound so the outside faces out: the CPU build's choice for a sheet that does not fold back over the
		// face below (the crest runs so (b - a) x travel <= 0, so the face normal at the root points up, along the
		// sheet's normal there).
		const bool flip = breaker_job.winding <= 0.0f;
		indices.resize((cap - 1) * ring * 6);
		int32_t *wi = indices.ptrw();
		int q = 0;
		for (int sl = 0; sl + 1 < cap; sl++) {
			for (int tb = 0; tb < tubes; tb++) {
				const int r0 = sl * ring + tb * tube;
				const int r1 = r0 + ring;
				for (int r = 0; r < tube; r++) {
					const int rn = (r + 1) % tube;
					const int qa = r0 + r, qb = r1 + r, qc = r1 + rn, qd = r0 + rn;
					wi[q++] = qa;
					wi[q++] = flip ? qc : qb;
					wi[q++] = flip ? qb : qc;
					wi[q++] = qa;
					wi[q++] = flip ? qd : qc;
					wi[q++] = flip ? qc : qd;
				}
			}
		}
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = verts;
		arrays[Mesh::ARRAY_NORMAL] = normals;
		arrays[Mesh::ARRAY_TEX_UV2] = uv2;
		arrays[Mesh::ARRAY_INDEX] = indices;
		breaker_mesh->clear_surfaces();
		breaker_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		breaker_gpu_capacity = cap;
		breaker_gpu_mesh_samples = samples;
		breaker_gpu_mesh_splash = breaker_gpu_splash;
	}
	if (!_breaker_ready() || (!p_visible && breaker_rings_tex.is_valid())) {
		breaker_instance->set_visible(false); // Nothing breaks: no records to send, no material to keep in step.
		return;
	}
	// The records, padded to the mesh's slots with empty ones (the slots past this tick's rings drop out).
	const int rows = (breaker_gpu_capacity + 255) / 256;
	Vector<uint8_t> bytes;
	bytes.resize(rows * 256 * 16 * sizeof(float));
	float *w = (float *)bytes.ptrw();
	const int have = MIN((int)j.rings.size() / 16, rows * 256);
	memcpy(w, j.rings.ptr(), have * 16 * sizeof(float));
	for (int sl = have; sl < rows * 256; sl++) {
		memset(w + sl * 16, 0, 16 * sizeof(float));
		w[sl * 16 + 3] = -1.0f;
	}
	Ref<Image> img = Image::create_from_data(1024, rows, false, Image::FORMAT_RGBAF, bytes);
	if (breaker_rings_tex.is_valid() && breaker_rings_tex->get_height() == rows) {
		breaker_rings_tex->update(img);
	} else {
		breaker_rings_tex = ImageTexture::create_from_image(img);
	}
	Ref<Material> mat = _breaker_material();
	Ref<ShaderMaterial> sm = mat;
	if (sm.is_valid()) {
		sm->set_shader_parameter("lip_rings_tex", breaker_rings_tex);
		sm->set_shader_parameter("lip_samples", samples);
		sm->set_shader_parameter("lip_root_on_surface", breaker_gpu_root);
		sm->set_shader_parameter("lip_splash", breaker_gpu_splash);
	}
	if (breaker_instance->get_material_override() != mat) {
		breaker_instance->set_material_override(mat); // Setting it again updates the instance all the same.
	}
	if (p_visible) {
		// Round this tick's rings, not the whole simulated square: lips off the view or behind a hill are not drawn.
		breaker_instance->set_custom_aabb(j.box);
	}
	breaker_instance->set_visible(p_visible);
}

// A turn about the vertical for each droplet, so that a crowd of them shows its few-sided shapes from every side.
static void _spray_droplet_turn(const Ref<ParticleProcessMaterial> &p_material) {
	p_material->set_particle_flag(ParticleProcessMaterial::PARTICLE_FLAG_ROTATE_Y, true);
	p_material->set_param_min(ParticleProcessMaterial::PARAM_ANGLE, 0.0f);
	p_material->set_param_max(ParticleProcessMaterial::PARAM_ANGLE, 360.0f);
}

// The spray: one GPUParticles3D emitting from up to 512 points a tick, drawn from the lip's emitters in
// proportion to their rates (systematic resampling), at a total rate that follows theirs.
void PhysXWaterSurface3D::_update_breaker_spray(const LocalVector<Vector3> &p_points, const LocalVector<Vector3> &p_dirs, const LocalVector<float> &p_weights, float p_rate, float p_speed) {
	if (!shore_spray || p_points.is_empty()) {
		if (breaker_spray != nullptr) {
			breaker_spray->set_emitting(false);
		}
		return;
	}
	constexpr int POINTS = 512;
	const float lifetime = 0.9f;
	if (breaker_spray == nullptr) {
		breaker_spray = memnew(GPUParticles3D);
		breaker_spray->set_name("BreakerSpray");
		breaker_spray->set_use_local_coordinates(false);
		breaker_spray->set_lifetime(lifetime);
		breaker_spray_material.instantiate();
		breaker_spray_material->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_DIRECTED_POINTS);
		breaker_spray_material->set_direction(Vector3(0, 0, 1)); // turned onto each point's direction
		breaker_spray_material->set_spread(18.0f);
		breaker_spray_material->set_gravity(Vector3(0, -9.81f, 0));
		breaker_spray_material->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 0.2f);
		breaker_spray_material->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 0.8f);
		breaker_spray_material->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 0.015f);
		breaker_spray_material->set_param_max(ParticleProcessMaterial::PARAM_SCALE, 0.045f);
		_spray_droplet_turn(breaker_spray_material);
		breaker_spray->set_process_material(breaker_spray_material);
		breaker_spray->set_draw_pass_mesh(0, _spray_droplet_mesh());
		add_child(breaker_spray, false, INTERNAL_MODE_BACK);
	}
	if (breaker_spray->get_amount() != shore_spray_amount) {
		breaker_spray->set_amount(shore_spray_amount);
	}
	Ref<Image> pts = Image::create_empty(POINTS, 1, false, Image::FORMAT_RGBAF);
	Ref<Image> dirs = Image::create_empty(POINTS, 1, false, Image::FORMAT_RGBAF);
	float total = 0.0f;
	for (float w : p_weights) {
		total += w;
	}
	const float step = total / POINTS;
	float next = step * breaker_rng.randf();
	float acc = 0.0f;
	int used = 0;
	AABB box(p_points[0], Vector3());
	for (uint32_t i = 0; i < p_points.size() && used < POINTS; i++) {
		acc += p_weights[i];
		box.expand_to(p_points[i]);
		while (next < acc && used < POINTS) {
			// Ihmsen et al. sample a cylinder around the emitter; a jitter of a few cm does it here.
			const float draw_1 = breaker_rng.random(-0.08f, 0.08f);
			const float draw_2 = breaker_rng.random(0.0f, 0.06f);
			const float draw_3 = breaker_rng.random(-0.08f, 0.08f);
			const Vector3 j(draw_3, draw_2, draw_1);
			const Vector3 p = p_points[i] + j;
			pts->set_pixel(used, 0, Color(p.x, p.y, p.z));
			dirs->set_pixel(used, 0, Color(p_dirs[i].x, p_dirs[i].y, p_dirs[i].z));
			used++;
			next += step;
		}
	}
	for (uint32_t i = 0; i < p_points.size(); i++) {
		box.expand_to(p_points[i]);
	}
	if (used == 0) {
		breaker_spray->set_emitting(false);
		return;
	}
	if (breaker_spray_points_tex.is_null()) {
		breaker_spray_points_tex = ImageTexture::create_from_image(pts);
		breaker_spray_dirs_tex = ImageTexture::create_from_image(dirs);
		breaker_spray_material->set_emission_point_texture(breaker_spray_points_tex);
		breaker_spray_material->set_emission_normal_texture(breaker_spray_dirs_tex);
	} else {
		breaker_spray_points_tex->update(pts);
		breaker_spray_dirs_tex->update(dirs);
	}
	breaker_spray_material->set_emission_point_count(used);
	breaker_spray_material->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.6f * p_speed);
	breaker_spray_material->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 1.3f * p_speed);
	// At full ratio the node emits amount / lifetime droplets a second.
	breaker_spray->set_amount_ratio(CLAMP(p_rate * lifetime / shore_spray_amount, 0.0f, 1.0f));
	breaker_spray->set_visibility_aabb(box.grow(4.0f));
	breaker_spray->set_emitting(true);
}

void PhysXWaterSurface3D::set_shore_spray(bool p_enabled) {
	shore_spray = p_enabled;
	if (!shore_spray && breaker_spray != nullptr) {
		breaker_spray->set_emitting(false);
	}
}

void PhysXWaterSurface3D::set_shore_spray_amount(int p_amount) {
	shore_spray_amount = CLAMP(p_amount, 16, 65536);
}

// One droplet, shared by the surf's spray and the crests' spray.
Ref<Mesh> PhysXWaterSurface3D::_spray_droplet_mesh() {
	Ref<SphereMesh> drop;
	drop.instantiate();
	drop->set_radius(0.5f);
	drop->set_height(1.0f);
	drop->set_radial_segments(6);
	drop->set_rings(3);
	Ref<StandardMaterial3D> dm;
	dm.instantiate();
	dm->set_albedo(Color(0.95f, 0.97f, 1.0f));
	dm->set_roughness(0.5f);
	// Droplets pass most light on (back lighting, also under path tracing), so spray against the sun glows.
	dm->set_feature(BaseMaterial3D::FEATURE_BACKLIGHT, true);
	dm->set_backlight(Color(0.8f, 0.85f, 0.85f));

	// Far off, an octahedron: 8 triangles in place of 48. A level is picked by its error in the mesh's own units, which
	// knows nothing of a particle's scale, so the error is given at the largest droplet's (the materials' PARAM_SCALE).
	// It starts where that whole droplet is under two pixels at the default threshold.
	static constexpr float LARGEST = 0.05f;
	Array arrays = drop->get_mesh_arrays();
	PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
	PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
	PackedFloat32Array tangents = arrays[Mesh::ARRAY_TANGENT];
	PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
	const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	// A convex body's mean silhouette is a quarter of its surface (Cauchy), so with equal surfaces the spray keeps its
	// density.
	float surface = 0.0f;
	for (int i = 0; i < indices.size(); i += 3) {
		surface += 0.5f * (vertices[indices[i + 1]] - vertices[indices[i]]).cross(vertices[indices[i + 2]] - vertices[indices[i]]).length();
	}
	const float radius = Math::sqrt(surface / (4.0f * Math::sqrt(3.0f)));
	const int first = vertices.size();
	// Its silhouette still varies with the side seen, by a fifth. Each droplet has its own turn (_spray_droplet_turn()),
	// and this tilt keeps the mean over the turns within 4% of the sphere's from any height.
	const Basis tilt = Basis(Vector3(1, 0, 0), Math::deg_to_rad(24.0f)) * Basis(Vector3(0, 0, 1), Math::deg_to_rad(27.0f));
	const Vector3 corners[6] = { Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, -1, 0), Vector3(0, 0, 1), Vector3(0, 0, -1) };
	for (int i = 0; i < 6; i++) {
		const Vector3 corner = tilt.xform(corners[i]);
		vertices.push_back(corner * radius);
		normals.push_back(corner);
		const Vector3 tangent = tilt.xform(corners[(i + 2) % 6]);
		tangents.append_array({ float(tangent.x), float(tangent.y), float(tangent.z), 1.0f });
		uvs.push_back(Vector2(0.5f, 0.5f));
	}
	PackedInt32Array far_indices;
	for (int i = 0; i < 8; i++) {
		const int x = first + (i & 1);
		const int y = first + 2 + ((i >> 1) & 1);
		const int z = first + 4 + ((i >> 2) & 1);
		const bool flip = ((i & 1) + ((i >> 1) & 1) + ((i >> 2) & 1)) % 2 == 1;
		far_indices.append_array({ x, flip ? y : z, flip ? z : y }); // Clockwise from outside.
	}
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TANGENT] = tangents;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	Dictionary lods;
	lods[0.5f * LARGEST] = far_indices;
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays, TypedArray<Array>(), lods);
	mesh->surface_set_material(0, dm);
	return mesh;
}

void PhysXWaterSurface3D::set_crest_spray(bool p_enabled) {
	crest_spray = p_enabled;
	if (!crest_spray && crest_spray_node != nullptr) {
		crest_spray_node->set_emitting(false);
		crest_spume_node->set_emitting(false);
	}
}

void PhysXWaterSurface3D::set_crest_sheets(bool p_enabled) {
	crest_sheets = p_enabled;
	if (!crest_sheets) {
		sheets.clear();
		if (sheet_instance != nullptr) {
			sheet_instance->set_visible(false);
		}
	}
}

void PhysXWaterSurface3D::set_crest_sheet_amount(int p_amount) {
	crest_sheet_amount = CLAMP(p_amount, 1, 256);
}

namespace {
// Torn spray sheets (docs/ideas/water.md "Torn spray sheets"). UV = (along the crest 0..1, along the flight from the
// leading edge 0 to the root 1); COLOR = (age / life, seed, span / 8 m, 1).
const char *CREST_SHEET_SHADER_SRC = R"(
shader_type spatial;
// It casts no shadow (the instance's setting) but takes the sun's: a sheet under a cloud or in a cliff's shadow is dark.
#if defined(RT)
render_mode cull_disabled;
#else
render_mode blend_mix, cull_disabled, depth_draw_never;
#endif
uniform vec3 sheet_color : source_color = vec3(0.9, 0.93, 0.95);
uniform vec3 water_tint : source_color = vec3(0.55, 0.72, 0.74);

float s_hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float s_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(s_hash(i), s_hash(i + vec2(1.0, 0.0)), u.x), mix(s_hash(i + vec2(0.0, 1.0)), s_hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

void fragment() {
	float age = COLOR.r;
	vec2 o = vec2(COLOR.g * 173.0, COLOR.g * 59.0);
	float span_m = COLOR.b * 8.0; // metres along the crest
	// Spindrift: mostly a soft translucent veil of fine drops, densest and brightest at the lip, its density
	// patchy; its trailing fringe torn into a few threads of different widths and lengths that break into drops.
	// v = 0 at the leading edge (flown longest), 1 at the root on the crest's lip.
	float u = UV.x * span_m;
	float v = UV.y;
	float n1 = s_noise(vec2(u * 1.6, v * 2.0) + o);
	float n2 = s_noise(vec2(u * 4.5, v * 5.0 - age * 2.0) - o);
	float n3 = s_noise(vec2(u * 11.0, v * 9.0) + o.yx);
	// Where the veil ends and the fringe begins: ragged along the crest, creeping back toward the lip with age.
	float edge = mix(0.15, 0.55, age) + 0.25 * (s_noise(vec2(u * 2.2, 1.3) + o.yx) - 0.5);
	float veil_mask = smoothstep(edge - 0.06, edge + 0.12, v);
	float density = (0.45 + 0.4 * n1) * (0.75 + 0.35 * n2) * (0.85 + 0.15 * n3);
	float veil = veil_mask * density * mix(0.35, 0.8, smoothstep(0.3, 1.0, v));
	// Brighter ragged rim where the veil tears.
	veil += 0.25 * veil_mask * (1.0 - smoothstep(edge + 0.02, edge + 0.2, v)) * smoothstep(0.4, 0.7, n3);
	// Threads in the fringe only: a sparse few (most columns have none), each its own width and length.
	float lane = s_noise(vec2(u * 6.0, 0.5) + o);
	float width = mix(0.04, 0.16, s_noise(vec2(u * 2.0, 7.1) + o.yx));
	float to_line = 0.5 - abs(fract(u * 3.0 + 0.4 * n1) - 0.5); // 0 on a thread, 0.5 between
	float thread = (1.0 - smoothstep(0.4 * width, width, to_line)) * step(0.55, lane);
	float reach = s_noise(vec2(u * 5.0, 3.7) + o.yx);
	thread *= (1.0 - veil_mask) * smoothstep(0.0, 0.1, v - (edge - 0.1) * (1.0 - reach));
	// Breaking into drops along their length (Rayleigh-Plateau), more toward the tip.
	float beads = smoothstep(0.4, 0.7, s_noise(vec2(u * 30.0, v * 26.0) + o.yx * 1.7));
	thread *= mix(beads, 1.0, smoothstep(0.0, edge, v)) * 0.75;
	// A faint mist of loose drops left behind the fringe.
	float mist = 0.08 * (1.0 - veil_mask) * smoothstep(0.4, 0.8, n2);
	float body = max(veil, thread) + mist;
	// No clean edge anywhere: the ends along the crest fray, the root melts into the crest, the front into the air.
	float ends = smoothstep(0.0, 0.25, UV.x + 0.2 * (n2 - 0.5)) * smoothstep(0.0, 0.25, 1.0 - UV.x + 0.2 * (n1 - 0.5));
	// The front dissolves over its last third into the patchy density (no outline).
	ends *= smoothstep(0.0, 0.35, v + 0.25 * (n2 - 0.5)) * (1.0 - smoothstep(0.985, 1.0, v));
	float cover = clamp(body, 0.0, 1.0) * ends;
	// Fading out as it ends, and edge-on (a thin veil seen side-on is next to nothing).
	cover *= 1.0 - smoothstep(0.7, 1.0, age);
	cover *= smoothstep(0.05, 0.3, abs(dot(NORMAL, VIEW)));
	// Brightest at the root, white spray; the unbroken film at the lip is tinted water.
	vec3 col = mix(sheet_color, water_tint, 0.3 * smoothstep(0.85, 1.0, v) * (1.0 - age));
	ALBEDO = col;
	// Thin water and droplets glow with the light behind them.
	BACKLIGHT = col * 0.9;
	ROUGHNESS = 0.35;
	SPECULAR = 0.5;
#if defined(RT)
	// Stochastic transparency (Enderton et al. 2010), as the falls' sheets: each texel is the sheet or nothing.
	ALPHA = s_hash(floor(vec2(UV.x * 600.0, UV.y * 200.0)) + o) < cover * 0.85 ? 1.0 : 0.0;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
#else
	ALPHA = cover * 0.85;
#endif
}
)";
} // namespace

// Each sheet is a ribbon fed from its root on the crest for its feed time: a row is the water that left the root at
// one moment, thrown downwind and up, its horizontal speed relaxing toward the wind near the surface (drag, about
// 0.6 s for millimetre drops) while it falls, so the sheet curls over downwind and drops back. The root rides the crest.
void PhysXWaterSurface3D::_update_crest_sheets(float p_dt) {
	const float wind_f = Math::smoothstep(12.0f, 20.0f, wind_speed);
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (!crest_sheets || cam == nullptr || Engine::get_singleton()->is_editor_hint() || cached_ocean.is_empty()) {
		if (sheet_instance != nullptr) {
			sheet_instance->set_visible(false);
		}
		sheets.clear();
		return;
	}
	const Vector2 wd = wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0);
	const Vector3 wind3(wd.x, 0.0f, wd.y);
	const Vector3 origin = get_global_position();
	const Vector3 cam_pos = cam->get_global_position();
	// Ageing.
	for (uint32_t i = 0; i < sheets.size();) {
		CrestSheet &sh = sheets[i];
		sh.age += p_dt;
		// Only while its root is on a crest: where the crest has run on or dropped from under the lip, the sheet
		// is gone within a few frames (never a fan hanging in the air with nothing beneath it).
		const Vector3 lip = sh.root + wind3 * (0.35f * wind_speed * MIN(sh.age, sh.feed));
		const float lip_y = _own_height(lip);
		if (Math::is_finite(lip_y) && (sh.root.y - lip_y > 0.35f || lip_y - sh.root.y > 0.6f)) {
			sh.life = MIN(sh.life, sh.age + 0.12f);
		}
		if (sh.age >= sh.life) {
			sheets.remove_at_unordered(i);
		} else {
			i++;
		}
	}
	// Spawning: a few candidate points a tick in front of the camera. The folding share they find (smoothed over about
	// a second) sets how many sheets the sea keeps in the air, all crest_sheet_amount from a gale's share of folds
	// (a third of a percent of the fold weight in front of the camera, as the bench storm shows at 22 m/s); new sheets start at the folds found, the strong ones far more often (weight squared).
	constexpr int CANDIDATES = 32;
	constexpr float NEAR = 8.0f;
	constexpr float FAR = 30.0f;
	const float mean_life = 1.05f;
	if (wind_f > 0.0f && cam_pos.y - (origin.y + _level()) < 4.0f * FAR) {
		const float threshold = _live_foam_threshold();
		const Vector3 fwd = -cam->get_global_transform().basis.get_column(2);
		const float cam_yaw = Math::atan2(fwd.z, fwd.x);
		LocalVector<Vector3> folds;
		LocalVector<float> fold_w;
		float sum = 0.0f;
		float sum2 = 0.0f;
		for (int c = 0; c < CANDIDATES; c++) {
			const float r = NEAR + (FAR - NEAR) * sheet_rng.randf(); // more of them near, where they read
			// In front of the camera (a 130 degree fan): the budget goes where it is seen.
			const float a = cam_yaw + sheet_rng.random(-1.13f, 1.13f);
			const float x = cam_pos.x + r * Math::cos(a) - grid_center.x;
			const float z = cam_pos.z + r * Math::sin(a) - grid_center.y;
			if (!is_wet(Vector3(x + grid_center.x, origin.y, z + grid_center.y))) {
				continue;
			}
			const float fade = _ocean_fade_at(x, z);
			Vector3 p;
			const float jac = _ocean_jacobian_at(x, z, fade, p);
			const float w = CLAMP((threshold - jac) / 0.25f, 0.0f, 1.0f) * fade;
			if (w > 0.0f) {
				folds.push_back(p);
				fold_w.push_back(w * w);
				sum += w;
				sum2 += w * w;
			}
		}
		sheet_fold_share = Math::lerp(sheet_fold_share, sum / CANDIDATES, MIN(p_dt / 1.0f, 1.0f));
		const float target = crest_sheet_amount * MIN(sheet_fold_share * 300.0f, 1.0f) * wind_f;
		sheet_spawn += target / mean_life * p_dt;
		while (sheet_spawn >= 1.0f && !folds.is_empty() && (int)sheets.size() < crest_sheet_amount) {
			sheet_spawn -= 1.0f;
			float pick = sheet_rng.randf() * sum2;
			uint32_t k = 0;
			while (k + 1 < folds.size() && pick > fold_w[k]) {
				pick -= fold_w[k];
				k++;
			}
			const Vector3 p = folds[k];
			CrestSheet sh;
			sh.root = p + Vector3(0.0f, origin.y, 0.0f);
			// On the rendered surface (every cascade, not only the one the fold test reads).
			const float sy = _own_height(sh.root);
			if (!Math::is_finite(sy) || sy < origin.y + 0.3f) {
				continue; // a fold below the mean sea is no crest the wind can tear
			}
			sh.root.y = sy;
			const float turn = sheet_rng.random(-0.45f, 0.45f);
			sh.throw_dir = Vector3(wd.x * Math::cos(turn) - wd.y * Math::sin(turn), 0.0f, wd.x * Math::sin(turn) + wd.y * Math::cos(turn));
			sh.across = Vector3(-sh.throw_dir.z, 0.0f, sh.throw_dir.x);
			sh.speed = sheet_rng.random(0.4f, 0.7f) * wind_speed;
			sh.rise = sheet_rng.random(3.0f, 6.0f) * Math::lerp(0.8f, 1.2f, wind_f);
			sh.span = sheet_rng.random(2.5f, 6.0f);
			sh.feed = sheet_rng.random(0.3f, 0.6f);
			sh.life = sheet_rng.random(0.8f, 1.3f);
			sh.seed = sheet_rng.randf();
			sheets.push_back(sh);
		}
		sheet_spawn = MIN(sheet_spawn, 1.0f); // no burst saved up while nothing folded
	}
	if (sheet_instance == nullptr) {
		sheet_instance = memnew(MeshInstance3D);
		sheet_instance->set_name("CrestSheets");
		sheet_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		add_child(sheet_instance, false, INTERNAL_MODE_BACK);
		sheet_mesh.instantiate();
		sheet_instance->set_mesh(sheet_mesh);
		Ref<Shader> sh = water_shared_shader(CREST_SHEET_SHADER_SRC);
		sheet_material.instantiate();
		sheet_material->set_shader(sh);
		// After the sea in the transparent pass (it is sorted with it by distance, and its huge box would draw over).
		sheet_material->set_render_priority(1);
	}
	sheet_mesh->clear_surfaces();
	if (sheets.is_empty()) {
		sheet_instance->set_visible(false);
		return;
	}
	// The mesh in the node's space (it may sit anywhere); the sheets are kept in the world.
	const Transform3D to_local = get_global_transform().affine_inverse();
	constexpr int ROWS = 16;
	constexpr int COLS = 10;
	const float crest_speed = 0.35f * wind_speed; // the short breaking crests' phase speed, roughly
	const float wind_near = 0.6f * wind_speed; // the wind a metre or two above the water, for the drag
	const float drag_t = 0.6f;
	constexpr float GRAVITY_Y = -9.81f;
	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedColorArray colors;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	verts.resize(sheets.size() * ROWS * COLS);
	normals.resize(verts.size());
	colors.resize(verts.size());
	uvs.resize(verts.size());
	Vector3 *vw = verts.ptrw();
	Vector3 *nw = normals.ptrw();
	Color *cw = colors.ptrw();
	Vector2 *uw = uvs.ptrw();
	AABB box;
	bool first = true;
	for (uint32_t k = 0; k < sheets.size(); k++) {
		const CrestSheet &sh = sheets[k];
		const float fed = MIN(sh.age, sh.feed);
		const int base = k * ROWS * COLS;
		for (int r = 0; r < ROWS; r++) {
			// Row r left the root at tau (r = 0 the first water out, the leading edge; the last row the root).
			const float v = (float)r / (ROWS - 1);
			const float tau = fed * v;
			const float f = sh.age - tau;
			const Vector3 root = sh.root + wind3 * crest_speed * tau;
			for (int c = 0; c < COLS; c++) {
				const float u = (float)c / (COLS - 1);
				// Each column's throw differs a little: a ragged sheet that twists as it flies.
				// Smooth along the crest and the same for every row (a twist per row crumpled the sheet into facets).
				const float j1 = Math::sin(sh.seed * 61.0f + u * 3.1f);
				const float j2 = Math::sin(sh.seed * 37.0f + u * 4.3f);
				const float rise = sh.rise * (1.0f + 0.25f * j1);
				const float speed = sh.speed * (1.0f + 0.15f * j2);
				// Horizontal: u(t) = U + (u0 - U) e^(-t/T), integrated.
				const float relax = drag_t * (1.0f - Math::exp(-f / drag_t));
				Vector3 pos = root + sh.throw_dir * (speed * relax) + wind3 * (wind_near * (f - relax));
				pos.y += rise * f + 0.5f * GRAVITY_Y * f * f;
				// Spread along the crest as it flies.
				pos += sh.across * (sh.span * (u - 0.5f) * (1.0f + 0.8f * f));
				const int idx = base + r * COLS + c;
				vw[idx] = to_local.xform(pos);
				cw[idx] = Color(sh.age / sh.life, sh.seed, MIN(sh.span / 8.0f, 1.0f), 1.0f);
				uw[idx] = Vector2(u, v);
				if (first) {
					box = AABB(vw[idx], Vector3());
					first = false;
				} else {
					box.expand_to(vw[idx]);
				}
			}
		}
		// Normals from the grid.
		for (int r = 0; r < ROWS; r++) {
			for (int c = 0; c < COLS; c++) {
				const int idx = base + r * COLS + c;
				const Vector3 dr = vw[base + MIN(r + 1, ROWS - 1) * COLS + c] - vw[base + MAX(r - 1, 0) * COLS + c];
				const Vector3 dc = vw[base + r * COLS + MIN(c + 1, COLS - 1)] - vw[base + r * COLS + MAX(c - 1, 0)];
				const Vector3 n = dc.cross(dr);
				nw[idx] = n.length_squared() > 1e-12f ? n.normalized() : Vector3(0, 1, 0);
			}
		}
		for (int r = 0; r + 1 < ROWS; r++) {
			for (int c = 0; c + 1 < COLS; c++) {
				const int i0 = base + r * COLS + c;
				indices.push_back(i0);
				indices.push_back(i0 + 1);
				indices.push_back(i0 + COLS);
				indices.push_back(i0 + 1);
				indices.push_back(i0 + COLS + 1);
				indices.push_back(i0 + COLS);
			}
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	sheet_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	sheet_instance->set_material_override(sheet_material);
	sheet_instance->set_custom_aabb(box.grow(1.0f));
	sheet_instance->set_visible(true);
}

void PhysXWaterSurface3D::set_crest_spray_amount(int p_amount) {
	crest_spray_amount = CLAMP(p_amount, 16, 65536);
}

float PhysXWaterSurface3D::_ocean_jacobian_at(float p_x, float p_z, float p_fade, Vector3 &r_point) const {
	struct Layer {
		const WaterOceanGrid *grid;
		int n;
		Vector2 domain;
	};
	Layer layers[MAX_WAVE_CASCADES];
	int count = 0;
	layers[count++] = { &cached_ocean, cached_ocean_n, cached_ocean_domain };
	for (const WaveCascade *c : extra_cascades) {
		if (count >= MAX_WAVE_CASCADES) {
			break;
		}
		layers[count++] = { &c->grid, c->n, c->cached_domain };
	}
	Vector2 oa, ob;
	const float w = _flow_phases(p_x, p_z, oa, ob);
	const float s = -choppiness * p_fade;
	float h = 0.0f, dxx = 0.0f, dzz = 0.0f, dxz = 0.0f;
	Vector2 d;
	for (int l = 0; l < count; l++) {
		const Layer &L = layers[l];
		if (!L.grid->has_displacement() || L.n <= 0) {
			continue;
		}
		// One cell either side: each layer's own resolution sets its slopes.
		const float e = MAX(L.domain.x, L.domain.y) / L.n;
		const float *height = L.grid->height(), *dx = L.grid->dx(), *dz = L.grid->dz();
		auto at = [&](const float *g, float x, float z) { return _ocean_flow_sample(g, x, z, w, oa, ob, L.n, L.domain); };
		h += at(height, p_x, p_z);
		d += Vector2(at(dx, p_x, p_z), at(dz, p_x, p_z));
		dxx += (at(dx, p_x + e, p_z) - at(dx, p_x - e, p_z)) / (2.0f * e);
		dzz += (at(dz, p_x, p_z + e) - at(dz, p_x, p_z - e)) / (2.0f * e);
		dxz += (at(dx, p_x, p_z + e) - at(dx, p_x, p_z - e)) / (2.0f * e);
	}
	r_point = Vector3(p_x + grid_center.x + s * d.x, _level() + h * p_fade, p_z + grid_center.y + s * d.y);
	return (1.0f + s * dxx) * (1.0f + s * dzz) - s * s * dxz * dxz;
}

// Spume (docs/ideas/water.md "Storm seas"): candidate resting points around the camera, kept where the summed
// surface folds past the whitecap threshold (the crests the shader whitens), as emitters for droplets blown
// downwind. Spume appears once the wind passes about 9 m/s (Monahan et al. 1986; Andreas 1998's spray
// generation function rises steeply above that), so its rate eases in between 9 and 20 m/s. Candidates fall
// denser near the camera (radius drawn uniformly, not by area), where droplets show.
void PhysXWaterSurface3D::_impact_spray_off() {
	impact_spray_rate = 0.0f;
	if (impact_spray_node != nullptr) {
		impact_spray_node->set_emitting(false);
		impact_cloud_node->set_emitting(false);
	}
}

// Each arriving crest at a steep face (Peregrine 2003, "Water-wave impact on walls", Annu. Rev. Fluid Mech. 35):
// gentle, unbroken waves are reflected (a standing wave: the water rises and falls at the face, no spray); a wave
// breaking or about to break as it reaches the face focuses into a vertical jet ("flip-through") or slams an air
// pocket, with up-rush speeds of two to three times sqrt(g (h + H)) and more, which breaks into drops and a white
// cloud. Breaking at the face: the depth-limited index H / h past about 0.4 (McCowan's 0.78 at full; Takahashi et
// al. 1994 see impulsive wall pressures from there) or a crest already folding (the whitecap test). The jet launch
// speed is (1.5 + 1.5 breaking) sqrt(g H): it peaks at 1.1 to 4.5 wave heights.
void PhysXWaterSurface3D::_update_impact_spray() {
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (!impact_spray || !contact_foam || !contact_shown || contact_map.get_map().sites.is_empty() || cam == nullptr || Engine::get_singleton()->is_editor_hint() || cached_ocean.is_empty()) {
		_impact_spray_off();
		return;
	}
	// Every fourth frame, spray or not: a calm lake would otherwise search its whole shore for a crest every frame.
	if ((impact_spray_tick++ & 3) != 0) {
		return;
	}
	constexpr int CANDIDATES = 384;
	constexpr int POINTS = 256;
	constexpr float RADIUS = 90.0f;
	constexpr float GRAVITY = 9.81f;
	const Vector3 origin = get_global_position();
	const float level = origin.y + _level();
	const Vector3 cam_pos = cam->get_global_position();
	// The sea's significant height and the way its energy travels (both systems, by variance).
	const float u = MAX(wind_speed, 0.5f);
	const float hs_wind = MIN(0.21f * u * u / GRAVITY, 0.0016f * u * Math::sqrt(get_effective_fetch() / GRAVITY)) * wave_amplitude;
	const Vector4 rs = _remote_swell();
	const float hs = Math::sqrt(hs_wind * hs_wind + rs.x * rs.x);
	if (hs < 0.05f) {
		_impact_spray_off();
		return;
	}
	const Vector2 wd = wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0);
	Vector2 travel = wd * hs_wind * hs_wind + Vector2(rs.z, rs.w) * rs.x * rs.x;
	travel = travel.length_squared() > 1e-8f ? travel.normalized() : wd;
	const float threshold = _live_foam_threshold();
	LocalVector<Vector3> pts;
	LocalVector<Vector3> dirs;
	LocalVector<float> wts;
	float total = 0.0f;
	float speed_sum = 0.0f;
	float height_sum = 0.0f;
	const LocalVector<WaterContactMap::Site> &impact_sites = contact_map.get_map().sites;
	const int count = impact_sites.size();
	for (int i = 0; i < CANDIDATES; i++) {
		const WaterContactMap::Site &s = impact_sites[impact_rng.rand() % count];
		if (Vector2(s.xz.x - cam_pos.x, s.xz.y - cam_pos.z).length_squared() > RADIUS * RADIUS) {
			continue;
		}
		const Vector3 at(s.xz.x, level, s.xz.y);
		const float surface = _own_height(at);
		if (!Math::is_finite(surface)) {
			continue;
		}
		const float eta = surface - level;
		// A crest arriving: the water up by a good part of the crest height and still rising (its speed costs as much to
		// find as its height, so only where the water is up).
		const float up = Math::smoothstep(0.15f, 0.6f, eta / (0.5f * hs));
		if (up <= 0.0f) {
			continue;
		}
		const float arrival = up * Math::smoothstep(0.0f, 0.4f, _own_vertical_speed(at));
		if (arrival <= 0.0f) {
			continue;
		}
		const float x = s.xz.x - grid_center.x;
		const float z = s.xz.y - grid_center.y;
		const float h = MAX(_rest_depth_at(x, z), 0.25f);
		const float wave_h = 2.0f * eta; // crest to trough, about twice the crest's rise
		float breaking = Math::smoothstep(0.4f, 0.78f, wave_h / h);
		const float fade = _ocean_fade_at(x, z);
		Vector3 fold_p;
		const float jac = _ocean_jacobian_at(x, z, fade, fold_p);
		breaking = MAX(breaking, CLAMP((threshold - jac) / 0.25f, 0.0f, 1.0f));
		// The faces the waves run at take the impact; waves bend round a rock, so its flanks still get some.
		const float exposure = 0.3f + 0.7f * MAX(-s.away.dot(travel), 0.0f);
		const float wgt = arrival * breaking * exposure;
		if (wgt <= 0.0f) {
			continue;
		}
		const float speed = (1.5f + 1.5f * breaking) * Math::sqrt(GRAVITY * MAX(wave_h, 0.1f));
		pts.push_back(Vector3(s.xz.x, surface, s.xz.y));
		// Up the face, leaning a little out over the water (the jet peels off the face as it slows).
		dirs.push_back(Vector3(s.away.x * 0.25f, 1.0f, s.away.y * 0.25f).normalized());
		wts.push_back(wgt);
		total += wgt;
		speed_sum += speed * wgt;
		height_sum += wave_h * wgt;
	}
	if (total <= 0.0f) {
		_impact_spray_off();
		return;
	}
	const float speed = speed_sum / total;
	const float wave_h = height_sum / total;
	const float lifetime = 3.0f;
	if (impact_spray_node == nullptr) {
		impact_spray_node = memnew(GPUParticles3D);
		impact_spray_node->set_name("ImpactSpray");
		impact_spray_node->set_use_local_coordinates(false);
		impact_spray_node->set_lifetime(lifetime);
		impact_spray_material.instantiate();
		impact_spray_material->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_DIRECTED_POINTS);
		impact_spray_material->set_direction(Vector3(0, 1, 0));
		impact_spray_material->set_spread(12.0f);
		impact_spray_material->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 0.2f);
		impact_spray_material->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 0.8f);
		impact_spray_material->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 0.015f);
		impact_spray_material->set_param_max(ParticleProcessMaterial::PARAM_SCALE, 0.05f);
		_spray_droplet_turn(impact_spray_material);
		impact_spray_node->set_process_material(impact_spray_material);
		impact_spray_node->set_draw_pass_mesh(0, _spray_droplet_mesh());
		add_child(impact_spray_node, false, INTERNAL_MODE_BACK);
		// The white cloud: the jet's broken water and fine spray, soft puffs as the crest spume draws them.
		if (crest_spume_node == nullptr) {
			_make_crest_spume();
		}
		impact_cloud_node = memnew(GPUParticles3D);
		impact_cloud_node->set_name("ImpactCloud");
		impact_cloud_node->set_use_local_coordinates(false);
		impact_cloud_node->set_lifetime(2.5);
		impact_cloud_material = crest_spume_material->duplicate();
		impact_cloud_material->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_DIRECTED_POINTS);
		impact_cloud_material->set_direction(Vector3(0, 1, 0));
		impact_cloud_material->set_spread(25.0f);
		impact_cloud_node->set_process_material(impact_cloud_material);
		impact_cloud_node->set_draw_pass_mesh(0, crest_spume_node->get_draw_pass_mesh(0));
		add_child(impact_cloud_node, false, INTERNAL_MODE_BACK);
	}
	if (impact_spray_node->get_amount() != impact_spray_amount) {
		impact_spray_node->set_amount(impact_spray_amount);
	}
	const int cloud_amount = MAX(16, impact_spray_amount / 16);
	if (impact_cloud_node->get_amount() != cloud_amount) {
		impact_cloud_node->set_amount(cloud_amount);
	}
	// Systematic resampling by weight into the emission points, spread along the face.
	Ref<Image> img = Image::create_empty(POINTS, 1, false, Image::FORMAT_RGBAF);
	Ref<Image> nrm = Image::create_empty(POINTS, 1, false, Image::FORMAT_RGBAF);
	const float step = total / POINTS;
	float next = step * impact_rng.randf();
	float acc = 0.0f;
	int used = 0;
	AABB box(pts[0], Vector3());
	for (uint32_t i = 0; i < pts.size() && used < POINTS; i++) {
		acc += wts[i];
		box.expand_to(pts[i]);
		while (next < acc && used < POINTS) {
			const float draw_1 = impact_rng.random(-0.4f, 0.4f);
			const float draw_2 = impact_rng.random(0.0f, 0.2f);
			const float draw_3 = impact_rng.random(-0.4f, 0.4f);
			const Vector3 p = pts[i] + Vector3(draw_3, draw_2, draw_1);
			img->set_pixel(used, 0, Color(p.x, p.y, p.z));
			nrm->set_pixel(used, 0, Color(dirs[i].x, dirs[i].y, dirs[i].z));
			used++;
			next += step;
		}
	}
	if (impact_points_tex.is_null()) {
		impact_points_tex = ImageTexture::create_from_image(img);
		impact_normals_tex = ImageTexture::create_from_image(nrm);
		impact_spray_material->set_emission_point_texture(impact_points_tex);
		impact_spray_material->set_emission_normal_texture(impact_normals_tex);
		impact_cloud_material->set_emission_point_texture(impact_points_tex);
		impact_cloud_material->set_emission_normal_texture(impact_normals_tex);
	} else {
		impact_points_tex->update(img);
		impact_normals_tex->update(nrm);
	}
	impact_spray_material->set_emission_point_count(used);
	impact_cloud_material->set_emission_point_count(used);
	// The jet's speeds about the mean, carried a little downwind as it falls.
	impact_spray_material->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.6f * speed);
	impact_spray_material->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 1.15f * speed);
	impact_spray_material->set_gravity(Vector3(wd.x * 0.1f * wind_speed, -GRAVITY, wd.y * 0.1f * wind_speed));
	impact_cloud_material->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.25f * speed);
	impact_cloud_material->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.5f * speed);
	impact_cloud_material->set_gravity(Vector3(wd.x * 0.2f * wind_speed, -3.0f, wd.y * 0.2f * wind_speed));
	// The cloud's puffs as wide as the jet is high, a few metres for a metre wave.
	impact_cloud_material->set_param_min(ParticleProcessMaterial::PARAM_SCALE, CLAMP(0.5f * wave_h, 0.4f, 3.0f));
	impact_cloud_material->set_param_max(ParticleProcessMaterial::PARAM_SCALE, CLAMP(1.5f * wave_h, 1.0f, 6.0f));
	// Rate: the impacting share of the candidates, up to amount / lifetime.
	const float share = total / CANDIDATES;
	impact_spray_rate = impact_spray_amount / lifetime * CLAMP(share * 12.0f, 0.0f, 1.0f);
	const float ratio = CLAMP(impact_spray_rate * lifetime / impact_spray_amount, 0.0f, 1.0f);
	impact_spray_node->set_amount_ratio(ratio);
	impact_cloud_node->set_amount_ratio(ratio);
	const float reach = speed * speed / (2.0f * GRAVITY) + 6.0f;
	impact_spray_node->set_visibility_aabb(box.grow(reach));
	impact_cloud_node->set_visibility_aabb(box.grow(reach));
	impact_spray_node->set_emitting(true);
	impact_cloud_node->set_emitting(true);
}

void PhysXWaterSurface3D::set_impact_spray(bool p_enabled) {
	impact_spray = p_enabled;
	if (!impact_spray) {
		_impact_spray_off();
	}
}

void PhysXWaterSurface3D::set_impact_spray_amount(int p_amount) {
	impact_spray_amount = MAX(p_amount, 16);
}

void PhysXWaterSurface3D::_update_crest_spray() {
	const float wind_f = Math::smoothstep(9.0f, 20.0f, wind_speed);
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (!crest_spray || wind_f <= 0.0f || cam == nullptr || Engine::get_singleton()->is_editor_hint() || cached_ocean.is_empty()) {
		crest_spray_rate = 0.0f;
		if (crest_spray_node != nullptr) {
			crest_spray_node->set_emitting(false);
			crest_spume_node->set_emitting(false);
		}
		return;
	}
	// The emitters are refreshed every fourth tick (the crests move a few metres in that time; the points stay
	// valid between), from 384 candidates: about 0.1 ms a tick on the cloud CPU, against 1.8 ms for 1024 every
	// tick.
	if ((crest_spray_tick++ & 3) != 0) {
		return;
	}
	constexpr int CANDIDATES = 384;
	constexpr int POINTS = 256;
	constexpr float RADIUS = 40.0f;
	const float lifetime = 1.2f;
	const Vector3 origin = get_global_position();
	const Vector3 cam_pos = cam->get_global_position();
	// Out of reach of the sea (high above it): nothing to see.
	if (cam_pos.y - (origin.y + _level()) > 4.0f * RADIUS) {
		crest_spray_rate = 0.0f;
		if (crest_spray_node != nullptr) {
			crest_spray_node->set_emitting(false);
			crest_spume_node->set_emitting(false);
		}
		return;
	}
	const float threshold = _live_foam_threshold();
	LocalVector<Vector3> pts;
	LocalVector<float> wts;
	float total = 0.0f;
	for (int i = 0; i < CANDIDATES; i++) {
		// Not at the lens: droplets a few metres off fill the view as balls.
		const float r = 8.0f + (RADIUS - 8.0f) * crest_rng.randf();
		const float a = Math::TAU * crest_rng.randf();
		const float x = cam_pos.x + r * Math::cos(a) - grid_center.x;
		const float z = cam_pos.z + r * Math::sin(a) - grid_center.y;
		if (!is_wet(Vector3(x + grid_center.x, origin.y, z + grid_center.y))) {
			continue;
		}
		const float fade = _ocean_fade_at(x, z);
		Vector3 p;
		const float jac = _ocean_jacobian_at(x, z, fade, p);
		const float wgt = CLAMP((threshold - jac) / 0.25f, 0.0f, 1.0f) * fade;
		if (wgt > 0.0f) {
			pts.push_back(p + Vector3(0.0f, origin.y, 0.0f));
			wts.push_back(wgt);
			total += wgt;
		}
	}
	if (total <= 0.0f) {
		crest_spray_rate = 0.0f;
		if (crest_spray_node != nullptr) {
			crest_spray_node->set_emitting(false);
			crest_spume_node->set_emitting(false);
		}
		return;
	}
	if (crest_spray_node == nullptr) {
		crest_spray_node = memnew(GPUParticles3D);
		crest_spray_node->set_name("CrestSpray");
		crest_spray_node->set_use_local_coordinates(false);
		crest_spray_node->set_lifetime(lifetime);
		crest_spray_material.instantiate();
		crest_spray_material->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_POINTS);
		crest_spray_material->set_spread(20.0f);
		crest_spray_material->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 0.1f);
		crest_spray_material->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 0.4f);
		crest_spray_material->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 0.015f);
		crest_spray_material->set_param_max(ParticleProcessMaterial::PARAM_SCALE, 0.04f);
		_spray_droplet_turn(crest_spray_material);
		crest_spray_node->set_process_material(crest_spray_material);
		crest_spray_node->set_draw_pass_mesh(0, _spray_droplet_mesh());
		add_child(crest_spray_node, false, INTERNAL_MODE_BACK);
		_make_crest_spume();
	}
	if (crest_spray_node->get_amount() != crest_spray_amount) {
		crest_spray_node->set_amount(crest_spray_amount);
	}
	// Systematic resampling by weight into the emission points.
	Ref<Image> img = Image::create_empty(POINTS, 1, false, Image::FORMAT_RGBAF);
	const float step = total / POINTS;
	float next = step * crest_rng.randf();
	float acc = 0.0f;
	int used = 0;
	AABB box(pts[0], Vector3());
	for (uint32_t i = 0; i < pts.size() && used < POINTS; i++) {
		acc += wts[i];
		box.expand_to(pts[i]);
		while (next < acc && used < POINTS) {
			const float draw_1 = crest_rng.random(-0.3f, 0.3f);
			const float draw_2 = crest_rng.random(0.0f, 0.15f);
			const float draw_3 = crest_rng.random(-0.3f, 0.3f);
			const Vector3 p = pts[i] + Vector3(draw_3, draw_2, draw_1);
			img->set_pixel(used, 0, Color(p.x, p.y, p.z));
			used++;
			next += step;
		}
	}
	if (crest_spray_points_tex.is_null()) {
		crest_spray_points_tex = ImageTexture::create_from_image(img);
		crest_spray_material->set_emission_point_texture(crest_spray_points_tex);
	} else {
		crest_spray_points_tex->update(img);
	}
	crest_spray_material->set_emission_point_count(used);
	// Torn off downwind and a little up, at a fair part of the wind's speed, then carried by it (a steady
	// downwind push standing in for the drag that brings small droplets up to the wind's speed).
	const Vector2 wd = wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0);
	crest_spray_material->set_direction(Vector3(wd.x, 0.35f, wd.y).normalized());
	crest_spray_material->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.25f * wind_speed);
	crest_spray_material->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.5f * wind_speed);
	crest_spray_material->set_gravity(Vector3(wd.x * 0.15f * wind_speed, -9.81f, wd.y * 0.15f * wind_speed));
	// Rate: the folding share of the candidates times the wind's, up to amount / lifetime.
	const float share = total / CANDIDATES;
	crest_spray_rate = crest_spray_amount / lifetime * CLAMP(share * 8.0f, 0.0f, 1.0f) * wind_f;
	crest_spray_node->set_amount_ratio(CLAMP(crest_spray_rate * lifetime / crest_spray_amount, 0.0f, 1.0f));
	crest_spray_node->set_visibility_aabb(box.grow(0.6f * wind_speed * lifetime + 4.0f));
	crest_spray_node->set_emitting(true);
	// The spume: the same crests, the same share, an eighth as many puffs, kept low (sheets blown along the crests, not plumes) (each a cloud of the droplets).
	crest_spume_material->set_emission_point_texture(crest_spray_points_tex);
	crest_spume_material->set_emission_point_count(used);
	crest_spume_material->set_direction(Vector3(wd.x, 0.06f, wd.y).normalized());
	crest_spume_material->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.2f * wind_speed);
	crest_spume_material->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, 0.4f * wind_speed);
	crest_spume_material->set_gravity(Vector3(wd.x * 0.2f * wind_speed, -2.5f, wd.y * 0.2f * wind_speed));
	const int spume_amount = MAX(16, crest_spray_amount / 8);
	if (crest_spume_node->get_amount() != spume_amount) {
		crest_spume_node->set_amount(spume_amount);
	}
	// Spume sheets need a near-gale (Beaufort 7 and up: "foam begins to be blown in streaks", spindrift from 8).
	crest_spume_node->set_amount_ratio(crest_spray_node->get_amount_ratio() * Math::smoothstep(14.0f, 20.0f, wind_speed));
	crest_spume_node->set_visibility_aabb(box.grow(0.6f * wind_speed * 2.0f + 6.0f));
	crest_spume_node->set_emitting(true);
}

// Spume (Monahan et al. 1986; Andreas 1998): past about 9 m/s the wind tears the crests into sheets of fine
// spray that read as white smoke blowing off each breaking wave, far bigger and softer than the droplets. Soft
// round blots facing the camera that grow and thin out as they spread, lit from behind (thin spray glows
// against the sun), as the falls' spray puffs.
void PhysXWaterSurface3D::_make_crest_spume() {
	crest_spume_node = memnew(GPUParticles3D);
	crest_spume_node->set_name("CrestSpume");
	crest_spume_node->set_use_local_coordinates(false);
	crest_spume_node->set_lifetime(2.0);
	crest_spume_material.instantiate();
	crest_spume_material->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_POINTS);
	crest_spume_material->set_spread(15.0f);
	crest_spume_material->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 1.0f);
	crest_spume_material->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 2.0f);
	crest_spume_material->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 1.2f);
	crest_spume_material->set_param_max(ParticleProcessMaterial::PARAM_SCALE, 3.5f);
	crest_spume_material->set_param_min(ParticleProcessMaterial::PARAM_ANGLE, -180.0f);
	crest_spume_material->set_param_max(ParticleProcessMaterial::PARAM_ANGLE, 180.0f);
	Ref<Curve> grow;
	grow.instantiate();
	grow->add_point(Vector2(0.0f, 0.3f));
	grow->add_point(Vector2(1.0f, 1.0f));
	Ref<CurveTexture> grow_tex;
	grow_tex.instantiate();
	grow_tex->set_curve(grow);
	crest_spume_material->set_param_texture(ParticleProcessMaterial::PARAM_SCALE, grow_tex);
	Ref<Gradient> fade;
	fade.instantiate();
	fade->set_offset(0, 0.0f);
	fade->set_color(0, Color(1, 1, 1, 0.0f));
	fade->set_offset(1, 1.0f);
	fade->set_color(1, Color(1, 1, 1, 0.0f));
	fade->add_point(0.1f, Color(1, 1, 1, 0.4f));
	fade->add_point(0.5f, Color(1, 1, 1, 0.2f));
	Ref<GradientTexture1D> fade_tex;
	fade_tex.instantiate();
	fade_tex->set_gradient(fade);
	crest_spume_material->set_color_ramp(fade_tex);
	crest_spume_node->set_process_material(crest_spume_material);
	Ref<QuadMesh> quad;
	quad.instantiate();
	Ref<Shader> sh;
	sh.instantiate();
	sh->set_code(R"(
shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, specular_disabled, billboard_particles;
uniform vec3 spray_color : source_color = vec3(0.93, 0.95, 0.97);
varying float seed;
void vertex() {
	seed = INSTANCE_CUSTOM.x;
}
float h(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}
float vn(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(h(i), h(i + vec2(1.0, 0.0)), u.x), mix(h(i + vec2(0.0, 1.0)), h(i + vec2(1.0, 1.0)), u.x), u.y);
}
void fragment() {
	// A ragged blot: the edge eaten by noise fixed to the puff (seeded by its random spin angle).
	vec2 q = UV * 2.0 - 1.0;
	float r = length(q);
	float n = 0.6 * vn(q * 2.5 + seed * 91.0) + 0.4 * vn(q * 6.0 - seed * 37.0);
	float blot = 1.0 - smoothstep(0.0, 1.0, r + 0.6 * (n - 0.5));
	ALBEDO = spray_color;
	BACKLIGHT = spray_color * 0.6;
	ROUGHNESS = 1.0;
	ALPHA = clamp(blot, 0.0, 1.0) * COLOR.a;
}
)");
	Ref<ShaderMaterial> qm;
	qm.instantiate();
	qm->set_shader(sh);
	quad->set_material(qm);
	crest_spume_node->set_draw_pass_mesh(0, quad);
	add_child(crest_spume_node, false, INTERNAL_MODE_BACK);
}

Dictionary PhysXWaterSurface3D::get_breaker_stats() const {
	Dictionary d;
	d["crest_points"] = breaker_stat_points;
	d["nearest"] = breaker_stat_points > 0 ? breaker_nearest : INFINITY; // m from the camera
	d["vertices"] = breaker_stat_vertices;
	d["triangles"] = breaker_stat_triangles;
	d["spray_rate"] = breaker_stat_spray_rate;
	d["cpu_ms"] = breaker_stat_ms;
	return d;
}

void PhysXWaterSurface3D::set_cull_margin(float p_margin) {
	cull_margin = MAX(p_margin, 0.0f);
	_update_cull_box();
}

// follow_weather: the sea takes its wind from the WeatherMap3D. Waves need time to grow: the Shore Protection
// Manual's (CERC 1984) duration for a fetch-limited sea, g t / U = 68.8 (g F / U^2)^(2/3), sets how fast the
// wind the spectrum sees follows the real one (a first-order lag of a third of that time, in weather time).
// The spectrum is updated in place (set_sea_state), so the waves keep their phases while they grow or turn.
void PhysXWaterSurface3D::_follow_weather(double p_delta) {
#ifdef MODULE_WEATHER_ENABLED
	// On by default (docs/ideas/wind.md): every water body takes the weather's wind, unless its wind was set by hand.
	if (!follow_weather || wind_explicit || Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return;
	}
	const WeatherMap3D *weather = WeatherMap3D::get_active();
	if (weather == nullptr) {
		return;
	}
	// A snapped weather (snap_to_settings(), or its first update) snaps the sea too, once the map's cells
	// hold the new state: a sample taken before reads the old wind.
	if (weather->get_snap_serial() != weather_snap_serial) {
		weather_snap_serial = weather->get_snap_serial();
		weather_sea_valid = false;
	}
	if (!weather_sea_valid && !weather->are_cells_fresh_since_snap()) {
		return;
	}
	// Weather time skipped by advance() grows the sea as well.
	const double skipped = weather->get_advanced_time() - weather_advanced_seen;
	weather_advanced_seen = weather->get_advanced_time();
	weather_check_accum += p_delta;
	if (weather_check_accum < 0.25 && weather_sea_valid && skipped <= 0.0) {
		return;
	}
	const double dt = weather_check_accum * weather->get_time_scale() + MAX(skipped, 0.0);
	weather_check_accum = 0.0;
	const Vector2 w = weather->get_mean_wind_at(get_global_position());
	const float target_speed = MAX(w.length(), 0.5f);
	const Vector2 target_dir = w.length_squared() > 1e-6f ? w.normalized() : (wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0));
	if (!weather_sea_valid) {
		weather_sea_speed = target_speed;
		weather_sea_direction = target_dir;
		weather_sea_valid = true;
	} else {
		const float g = 9.81f;
		const float u = MAX(weather_sea_speed, 0.5f);
		const float f = get_effective_fetch();
		const float t_full = 68.8f * Math::pow(g * f / (u * u), 2.0f / 3.0f) * u / g;
		const float a = 1.0f - Math::exp(-float(dt) / MAX(t_full / 3.0f, 1.0f));
		weather_sea_speed = Math::lerp(weather_sea_speed, target_speed, a);
		weather_sea_direction = weather_sea_direction.rotated(weather_sea_direction.angle_to(target_dir) * a).normalized();
	}
	const Vector2 cur_dir = wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0);
	if (Math::abs(weather_sea_speed - wind_speed) > 0.02f * wind_speed || Math::abs(cur_dir.angle_to(weather_sea_direction)) > Math::deg_to_rad(2.0f)) {
		set_sea_state(weather_sea_speed, weather_sea_direction, wave_amplitude, fetch);
	}
#endif
}

void PhysXWaterSurface3D::set_follow_weather(bool p_enabled) {
	follow_weather = p_enabled;
	wind_explicit = false;
	weather_sea_valid = false;
#ifdef MODULE_WEATHER_ENABLED
	if (const WeatherMap3D *weather = WeatherMap3D::get_active()) {
		weather_advanced_seen = weather->get_advanced_time();
	}
#endif
}

void PhysXWaterSurface3D::set_sea_state(float p_wind_speed, Vector2 p_wind_direction, float p_wave_amplitude, float p_fetch) {
	wind_speed = MAX(p_wind_speed, 0.01f);
	wind_direction = p_wind_direction;
	wave_amplitude = MAX(p_wave_amplitude, 0.0f);
	fetch = MAX(p_fetch, 0.0f);
	_reinit_spectrum();
}

// Move the ripple square to `p_world_position` (its XZ; the node's height is kept) WITHOUT a rebuild: the mesh, the FFT
// ocean and every texture stay bound (a rebuild left the sea undrawn for a frame -- a flash each time a camera-following
// square re-centred); the ripples are cleared. A footprint / per-cell seabed depends on where the grid is, so those
// still rebuild.
void PhysXWaterSurface3D::recenter(Vector3 p_world_position) {
	Vector3 p = get_global_position();
	p.x = p_world_position.x;
	p.z = p_world_position.z;
	if (!solver.is_available() || Engine::get_singleton()->is_editor_hint() || surface_mesh.is_valid() || seabed_from_floor || !cell_depth.is_empty()) {
		set_global_position(p);
		_rebuild();
		return;
	}
	set_global_position(p);
	grid_center = Vector2(p.x, p.z);
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("grid_center", grid_center);
	}
	solver.recenter(grid_center);
	_bake_plumes();
	cached_ripple_height.clear(); // (the old square's heights are not this one's)
	previous_ripple_height.clear();
	frames_since_refresh = REFRESH_EVERY_FRAMES;
}

// The floor changed: its depths are measured again on the next physics tick and written into the solver's textures in
// place (no rebuild, so ripples, foam and swash carry on). Rays need a physics tick, as in _rebuild().
void PhysXWaterSurface3D::remeasure_seabed() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	ERR_FAIL_COND_MSG(!seabed_from_floor, "PhysXWaterSurface3D: remeasure_seabed() needs seabed_from_floor.");
	seabed_remeasure_pending = true;
}

void PhysXWaterSurface3D::set_terrain_source(const NodePath &p_path) {
	terrain_source = p_path;
	if (is_inside_world()) {
		_connect_terrain();
		if (seabed_from_floor && !cell_depth.is_empty()) {
			remeasure_seabed();
		}
	}
}

void PhysXWaterSurface3D::_connect_terrain() {
	_disconnect_terrain();
	Node *terrain = terrain_source.is_empty() || !is_inside_tree() ? nullptr : get_node_or_null(terrain_source);
	if (terrain == nullptr || !terrain->has_signal(SNAME("holes_changed"))) {
		return;
	}
	const Callable cb = callable_mp(this, &PhysXWaterSurface3D::_on_terrain_holes_changed);
	if (!terrain->is_connected(SNAME("holes_changed"), cb)) { // connected before terrain_connected was set (a rebuild's re-wiring)
		terrain->connect(SNAME("holes_changed"), cb);
	}
	terrain_connected = terrain->get_instance_id();
}

void PhysXWaterSurface3D::_disconnect_terrain() {
	Object *terrain = ObjectDB::get_instance(terrain_connected);
	const Callable cb = callable_mp(this, &PhysXWaterSurface3D::_on_terrain_holes_changed);
	if (terrain != nullptr && terrain->is_connected(SNAME("holes_changed"), cb)) {
		terrain->disconnect(SNAME("holes_changed"), cb);
	}
	terrain_connected = ObjectID();
}

// Holes opened or closed, or the ground edited at run time (WorldGround.ground_edited): measure the seabed again when
// they touch the simulated square (shore depth, swash, shore
// foam and contact wetness all follow from it).
void PhysXWaterSurface3D::_on_terrain_holes_changed(const Rect2 &p_rect) {
	if (!seabed_from_floor || Engine::get_singleton()->is_editor_hint() || cell_depth.is_empty()) {
		return;
	}
	const Rect2 square(grid_center - 0.5f * active_domain_size, active_domain_size);
	if (p_rect.has_area() && !p_rect.intersects(square)) {
		return;
	}
	seabed_remeasure_pending = true;
}

// The sea state changed: a built solver regenerates its spectrum IN PLACE (no rebuild -- the waves keep their phases,
// ripples / wakes / foam survive: storms can ramp it); not built yet → the usual rebuild.
// Foam streaks with the wind: none below Beaufort 7 (about 14 m/s), full by Beaufort 9 (about 22 m/s).
void PhysXWaterSurface3D::_update_foam_streaks() {
	if (water_material.is_null()) {
		return;
	}
	const Vector2 wd = wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0);
	water_material->set_shader_parameter("foam_streaks", Math::smoothstep(14.0f, 22.0f, wind_speed));
	water_material->set_shader_parameter("foam_streak_dir", wd);
	water_material->set_shader_parameter("roller_dir", wd);
}

void PhysXWaterSurface3D::_reinit_spectrum() {
	_update_foam_streaks();
	if (solver.is_available() && !Engine::get_singleton()->is_editor_hint()) {
		solver.reinit_spectrum(wind_speed, wind_direction, wave_amplitude, get_effective_fetch());
		for (WaveCascade *c : extra_cascades) {
			c->solver.reinit_spectrum(wind_speed, wind_direction, wave_amplitude, get_effective_fetch());
		}
		if (detail_cascade != nullptr) {
			detail_cascade->solver.reinit_spectrum(wind_speed, wind_direction, wave_amplitude, get_effective_fetch());
		}
		_update_detail_material();
		_update_cull_box();
		// The shore waves carry the wind sea (all of it on enclosed water, on top of the swell on open sea): a new
		// wind re-bakes them once the height has moved by a tenth.
		if (shore_waves && shore_baked_height >= 0.0f && Math::abs(_shore_height() - shore_baked_height) > 0.1f * MAX(shore_baked_height, 0.05f)) {
			_bake_shore_waves();
		}
		return;
	}
	_rebuild();
}

void PhysXWaterSurface3D::set_current(Vector2 p_current) {
	if (current == p_current) {
		return;
	}
	current = p_current;
	_bake_flow();
}

void PhysXWaterSurface3D::set_flow_period(float p_period) {
	flow_period = MAX(p_period, 0.05f);
	solver.set_advected_ripples(live_advected_ripples, flow_period);
	_update_flow_material();
}

void PhysXWaterSurface3D::rebake_flow() {
	_bake_flow();
}

void PhysXWaterSurface3D::set_live_flow(bool p_enabled) {
	if (live_flow == p_enabled) {
		return;
	}
	live_flow = p_enabled;
	cached_live_velocity.clear();
	_send_flow_to_solver();
}

void PhysXWaterSurface3D::set_flow_foam_impact(bool p_enabled) {
	flow_foam_impact = p_enabled;
	solver.set_flow_foam(flow_foam, flow_foam_persistence, flow_foam_impact);
}

void PhysXWaterSurface3D::set_live_advected_ripples(bool p_enabled) {
	live_advected_ripples = p_enabled;
	solver.set_advected_ripples(live_advected_ripples, flow_period);
	_update_flow_material();
}

void PhysXWaterSurface3D::set_flow_foam(float p_strength) {
	flow_foam = MAX(p_strength, 0.0f);
	solver.set_flow_foam(flow_foam, flow_foam_persistence, flow_foam_impact);
	_update_flow_material();
}

void PhysXWaterSurface3D::set_flow_foam_persistence(float p_seconds) {
	flow_foam_persistence = MAX(p_seconds, 0.1f);
	solver.set_flow_foam(flow_foam, flow_foam_persistence, flow_foam_impact);
}

void PhysXWaterSurface3D::set_wall_friction(float p_friction) {
	wall_friction = MAX(p_friction, 0.0f);
	_send_flow_to_solver();
}

Ref<Texture2D> PhysXWaterSurface3D::get_live_flow_texture() const {
	flow_texture_shared = true; // others read it now, so the flow runs whether or not the water shows
	if (!live_flow || !solver.has_base_flux() || live_flow_texture.is_null() || !live_flow_texture->get_texture_rd_rid().is_valid()) {
		return Ref<Texture2D>();
	}
	return live_flow_texture;
}

void PhysXWaterSurface3D::_send_flow_to_solver() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	solver.set_base_flux(live_flow ? flow_faces : PackedFloat32Array(), wall_friction);
	_update_flow_material();
}

// The live part of the flow at grid-relative (x, z): the read-back face velocities averaged to
// cell centres, bilinear between them.
Vector2 PhysXWaterSurface3D::_live_flow_at(float p_x, float p_z) const {
	const int n = grid_resolution;
	if (cached_live_velocity.size() != n * n * 2) {
		return Vector2();
	}
	const float *v = cached_live_velocity.ptr();
	auto centre = [&](int x, int z) {
		const int i = z * n + x;
		const float u = 0.5f * (v[i * 2] + (x > 0 ? v[(i - 1) * 2] : 0.0f));
		const float w = 0.5f * (v[i * 2 + 1] + (z > 0 ? v[(i - n) * 2 + 1] : 0.0f));
		return Vector2(u, w);
	};
	const float gx = (p_x / active_domain_size.x + 0.5f) * n - 0.5f;
	const float gz = (p_z / active_domain_size.y + 0.5f) * n - 0.5f;
	if (gx < -0.5f || gz < -0.5f || gx > n - 0.5f || gz > n - 0.5f) {
		return Vector2();
	}
	const int x0 = CLAMP((int)Math::floor(gx), 0, n - 1);
	const int z0 = CLAMP((int)Math::floor(gz), 0, n - 1);
	const int x1 = MIN(x0 + 1, n - 1);
	const int z1 = MIN(z0 + 1, n - 1);
	const float fx = CLAMP(gx - x0, 0.0f, 1.0f);
	const float fz = CLAMP(gz - z0, 0.0f, 1.0f);
	return centre(x0, z0).lerp(centre(x1, z0), fx).lerp(centre(x0, z1).lerp(centre(x1, z1), fx), fz);
}

Ref<Texture2D> PhysXWaterSurface3D::get_flow_texture() const {
	return flow_cells.is_empty() ? Ref<Texture2D>() : Ref<Texture2D>(flow_texture);
}

void PhysXWaterSurface3D::_update_flow_material() {
	if (water_material.is_null()) {
		return;
	}
	// The live water's velocity when it runs (the surface's waves and foam then swirl round
	// rocks with it), else the baked flow.
	const bool live = live_flow && textures_bound && solver.has_base_flux() && live_flow_texture.is_valid() && live_flow_texture->get_texture_rd_rid().is_valid();
	const bool baked = !flow_cells.is_empty() && flow_texture.is_valid();
	water_material->set_shader_parameter("current", current);
	water_material->set_shader_parameter("flow_period", flow_period);
	_set_shader_feature(SHADER_FEATURE_FLOW, live || baked);
	water_material->set_shader_parameter("flow_baked", live || baked);
	_set_shader_feature(SHADER_FEATURE_FLOW, live && flow_foam > 0.0f);
	water_material->set_shader_parameter("flow_foam_live", live && flow_foam > 0.0f);
	water_material->set_shader_parameter("flow_tex", live ? Variant(live_flow_texture) : (baked ? Variant(flow_texture) : Variant()));
	const bool advected = live && live_advected_ripples && live_offset_texture.is_valid() && live_offset_texture->get_texture_rd_rid().is_valid();
	_set_shader_feature(SHADER_FEATURE_FLOW, advected);
	water_material->set_shader_parameter("flow_advected", advected);
	water_material->set_shader_parameter("flow_offset_tex", advected ? Variant(live_offset_texture) : Variant());
	const bool plumes = !plume_cells.is_empty() && plume_texture.is_valid();
	_set_shader_feature(SHADER_FEATURE_FLOW, plumes);
	water_material->set_shader_parameter("plume_enabled", plumes);
	water_material->set_shader_parameter("plume_tex", plumes ? Variant(plume_texture) : Variant());
}

void PhysXWaterSurface3D::set_inflow(int64_t p_owner, const Vector3 &p_at, const Vector3 &p_direction, float p_width, float p_discharge) {
	Inflow f;
	f.owner = p_owner;
	f.at = p_at;
	f.direction = Vector3(p_direction.x, 0.0f, p_direction.z).normalized();
	f.width = MAX(p_width, 0.1f);
	f.discharge = MAX(p_discharge, 0.0f);
	bool found = false;
	for (Inflow &e : inflows) {
		if (e.owner == p_owner) {
			e = f;
			found = true;
			break;
		}
	}
	if (!found) {
		inflows.push_back(f);
	}
	_settle_level();
	_bake_plumes();
}

void PhysXWaterSurface3D::clear_inflow(int64_t p_owner) {
	for (uint32_t k = 0; k < inflows.size(); k++) {
		if (inflows[k].owner == p_owner) {
			inflows.remove_at(k);
			_settle_level();
			_bake_plumes();
			return;
		}
	}
}

float PhysXWaterSurface3D::weir_discharge(float p_coefficient, float p_width, float p_head) {
	if (!(p_head > 0.0f) || !(p_width > 0.0f)) {
		return 0.0f;
	}
	// Critical depth (two thirds of the head) over the crest: Q = Cd (2/3)^(3/2) b sqrt(g) H^(3/2).
	return p_coefficient * 0.5443311f * p_width * Math::sqrt(9.81f) * p_head * Math::sqrt(p_head);
}

void PhysXWaterSurface3D::set_outflow(int64_t p_owner, const Vector3 &p_at, const Vector3 &p_direction, float p_width, float p_crest, float p_coefficient) {
	Outflow f;
	f.owner = p_owner;
	f.at = p_at;
	f.direction = Vector3(p_direction.x, 0.0f, p_direction.z).normalized();
	f.width = MAX(p_width, 0.1f);
	f.crest = p_crest;
	f.coefficient = MAX(p_coefficient, 0.0f);
	bool found = false;
	for (Outflow &e : outflows) {
		if (e.owner == p_owner) {
			if (e.at.distance_to(f.at) < 0.05f && e.direction.dot(f.direction) > 0.999f && Math::abs(e.width - f.width) < 1e-3f && Math::abs(e.crest - f.crest) < 1e-3f && Math::abs(e.coefficient - f.coefficient) < 1e-4f) {
				return; // unchanged (each rebuild of the river registers again)
			}
			e = f;
			found = true;
			break;
		}
	}
	if (!found) {
		outflows.push_back(f);
	}
	_settle_level();
	_bake_plumes();
}

void PhysXWaterSurface3D::clear_outflow(int64_t p_owner) {
	for (uint32_t k = 0; k < outflows.size(); k++) {
		if (outflows[k].owner == p_owner) {
			outflows.remove_at(k);
			_bake_plumes();
			return;
		}
	}
}

void PhysXWaterSurface3D::set_level_from_flows(bool p_enabled) {
	level_from_flows = p_enabled;
	_settle_level();
}

void PhysXWaterSurface3D::set_catchment_inflow(float p_discharge) {
	catchment_inflow = MAX(p_discharge, 0.0f);
	_settle_level();
}

float PhysXWaterSurface3D::get_outflow_discharge() const {
	const float level = (is_inside_tree() ? get_global_position().y : 0.0f) + water_level;
	float q = 0.0f;
	for (const Outflow &f : outflows) {
		q += weir_discharge(f.coefficient, f.width, level - f.crest);
	}
	return q;
}

// Storm runoff into a lake with outlets: the runoff's peak discharge over the lake's square (the network fills the
// lake's hollow, so its outlet cell gathers the catchment) less the storm flow its rivers already bring. The level
// settles again when that moves by over a tenth of the lake's inflow.
void PhysXWaterSurface3D::_rain_inflow_update(double p_delta) {
	if (const WorldWeather *ww = WorldContracts::weather()) {
		flood_clock += p_delta * ww->time_scale() / 86400.0;
	} else {
		flood_clock += p_delta / 86400.0;
	}
	if (!level_from_flows && shore_waves && !Engine::get_singleton()->is_editor_hint()) {
		// The sea's storm waves for its strandline, every 10 s.
		sea_check -= p_delta;
		if (sea_check <= 0.0) {
			sea_check = 10.0;
			const float h = _shore_height();
			sea_wave_h = h;
			if (h > sea_storm_h || flood_clock - sea_storm_t > 365.0) {
				sea_storm_h = h;
				sea_storm_t = flood_clock;
			}
		}
	}
	if (!level_from_flows || outflows.is_empty()) {
		return;
	}
	rain_check -= p_delta;
	if (rain_check > 0.0 || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	rain_check = 10.0;
	float q = 0.0f;
#ifdef MODULE_WEATHER_ENABLED
	if (const WeatherRunoff3D *ro = WeatherRunoff3D::get_active()) {
		q = ro->get_max_discharge_in(Rect2(grid_center - 0.5f * active_domain_size, active_domain_size));
		for (const Inflow &f : inflows) {
			Object *o = ObjectDB::get_instance(ObjectID((uint64_t)f.owner));
			if (o != nullptr && o->has_method(SNAME("get_rain_discharge"))) {
				q -= float(o->call(SNAME("get_rain_discharge")));
			}
		}
		q = MAX(q, 0.0f);
	}
#endif
	float q_in = catchment_inflow;
	for (const Inflow &f : inflows) {
		q_in += f.discharge;
	}
	if (Math::abs(q - rain_inflow) > 0.1f * MAX(q_in + rain_inflow, 0.05f) || (q == 0.0f && rain_inflow > 0.0f)) {
		rain_inflow = q;
		_settle_level();
	}
}

// The level budget (docs/ideas/water.md "Lake outlets"): steady state, where the outlets pass what flows in.
// A lake takes hours to days to settle, so it holds the settled level rather than creeping during play.
// When the level moves (over a centimetre) the rivers leaving and entering it rebuild on the new level.
float PhysXWaterSurface3D::_level_for_inflow(float p_q_in) const {
	const float q_in = p_q_in;
	float lo = Math::INF;
	for (const Outflow &f : outflows) {
		lo = MIN(lo, f.crest);
	}
	float hi = lo + 1.0f;
	auto q_out = [&](float p_level) -> float {
		float q = 0.0f;
		for (const Outflow &f : outflows) {
			q += weir_discharge(f.coefficient, f.width, p_level - f.crest);
		}
		return q;
	};
	while (q_out(hi) < q_in && hi < lo + 100.0f) {
		hi = lo + 2.0f * (hi - lo);
	}
	for (int it = 0; it < 40; it++) {
		const float mid = 0.5f * (lo + hi);
		if (q_out(mid) < q_in) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	return 0.5f * (lo + hi);
}

// High-water marks (docs/ideas/water.md "High-water marks"): the season's is the level at which the outlets pass the
// median annual flood (flood_peak_ratio times the base inflow: the rivers' own flow without their storm flow, and the
// catchment's), on flood_peak_day; a storm that raises the lake higher leaves its own mark, kept a year.
void PhysXWaterSurface3D::_flood_marks_update() {
	if (!level_from_flows || outflows.is_empty() || !is_inside_tree()) {
		flood_season = -Math::INF;
		flood_base = Math::INF;
		return;
	}
	float q_base = catchment_inflow;
	for (const Inflow &f : inflows) {
		float q = f.discharge;
		Object *o = ObjectDB::get_instance(ObjectID((uint64_t)f.owner));
		if (o != nullptr && o->has_method(SNAME("get_rain_discharge"))) {
			q -= float(o->call(SNAME("get_rain_discharge")));
		}
		q_base += MAX(q, 0.0f);
	}
	flood_season = _level_for_inflow(MAX(q_base, 0.001f) * flood_peak_ratio);
	flood_base = _level_for_inflow(MAX(q_base, 0.001f));
	const float now = get_global_position().y + water_level;
	if (rain_inflow > 0.0f && now > flood_storm) {
		flood_storm = now;
		flood_storm_t = flood_clock;
	}
}

// Stockdon et al. (2006), eq. 19: R2 = 1.1 (setup + swash / 2), setup 0.35 b sqrt(H0 L0), swash
// sqrt(H0 L0 (0.563 b^2 + 0.004)), L0 = g T^2 / 2 pi the deep-water wavelength; fitted over ten field experiments
// on natural beaches (slopes 0.01 to 0.15). On a dissipative beach (Iribarren under 0.3) the infragravity swash rules:
// R2 = 0.043 sqrt(H0 L0).
float PhysXWaterSurface3D::wave_runup(float p_height, float p_period, float p_slope) {
	if (!(p_height > 0.0f) || !(p_period > 0.0f)) {
		return 0.0f;
	}
	const float l0 = 9.81f * p_period * p_period / (float)Math::TAU;
	const float hl = Math::sqrt(p_height * l0);
	const float b = CLAMP(p_slope, 0.005f, 0.5f);
	if (b / Math::sqrt(p_height / l0) < 0.3f) {
		return 0.043f * hl;
	}
	return 1.1f * (0.35f * b * hl + 0.5f * hl * Math::sqrt(0.563f * b * b + 0.004f));
}

// The run-up of the highest storm of the last year on a beach of this slope; r_lately: one that came during play.
float PhysXWaterSurface3D::_storm_runup(float p_slope, bool &r_lately) const {
	// The year's storm: storm_wave_ratio times the waves the shore gets now (its fetch caps a lake's).
	// Enclosed water has no swell from outside: its own wind sea's height and its short period.
	const bool enclosed = surface_mesh.is_valid();
	const float h_now = sea_wave_h >= 0.0f ? sea_wave_h : (enclosed ? _shore_height() : swell_height / Math::SQRT2);
	const float period = enclosed ? _shore_period() : swell_period;
	const float h0 = h_now * storm_wave_ratio;
	r_lately = sea_storm_h > h0 && flood_clock - sea_storm_t < 365.0;
	if (r_lately) {
		return wave_runup(sea_storm_h, period * Math::sqrt(sea_storm_h / MAX(h_now, 0.01f)), p_slope);
	}
	// Storm seas keep their steepness (about 1 in 25 offshore), so the period grows as the square root of the height.
	return wave_runup(h0, period * Math::sqrt(storm_wave_ratio), p_slope);
}

// The mark on the steepest beach, or the gentlest: wave_runup() grows with the slope in each of its two ranges.
float PhysXWaterSurface3D::contract_water_high_water_top() const {
	if (!is_inside_tree()) {
		return -Math::INF;
	}
	if (!level_from_flows && shore_waves) {
		bool lately;
		return get_global_position().y + water_level + MAX(_storm_runup(0.0f, lately), _storm_runup(1.0f, lately));
	}
	return Math::is_finite(flood_season) ? MAX(flood_season, flood_storm) : -Math::INF;
}

// Distance of each ripple cell from the footprint: a vector distance transform (Danielsson 1980), two sweeps.
void PhysXWaterSurface3D::_build_shore_reach() {
	ShoreReach reach;
	const int n = grid_resolution;
	if (footprint_mask.size() == n * n) {
		reach.n = n;
		reach.cell = active_domain_size / (real_t)n;
		reach.lo = grid_center - active_domain_size * 0.5f;
		LocalVector<Vector2> to; // cells to the nearest one on the water
		to.resize(n * n);
		for (int i = 0; i < n * n; i++) {
			to[i] = footprint_mask[i] ? Vector2() : Vector2(1e4f, 1e4f);
		}
		auto take = [&](int p_x, int p_z, int p_dx, int p_dz) {
			const int x = p_x + p_dx;
			const int z = p_z + p_dz;
			if (x < 0 || z < 0 || x >= n || z >= n) {
				return;
			}
			const Vector2 v = to[z * n + x] + Vector2(p_dx, p_dz);
			if (v.length_squared() < to[p_z * n + p_x].length_squared()) {
				to[p_z * n + p_x] = v;
			}
		};
		for (int sweep = 0; sweep < 2; sweep++) {
			const int s = sweep == 0 ? 1 : -1;
			for (int k = 0; k < n; k++) {
				const int z = s > 0 ? k : n - 1 - k;
				for (int j = 0; j < n; j++) {
					const int x = s > 0 ? j : n - 1 - j;
					take(x, z, -s, 0);
					take(x, z, 0, -s);
					take(x, z, -s, -s);
					take(x, z, s, -s);
				}
				for (int j = n - 1; j >= 0; j--) {
					take(s > 0 ? j : n - 1 - j, z, s, 0);
				}
			}
		}
		reach.away.resize(n * n);
		float *w = reach.away.ptrw();
		for (int i = 0; i < n * n; i++) {
			// The shore runs somewhere in the first dry cell: that one still counts as at the water.
			w[i] = MAX(float((to[i] * reach.cell).length()) - float(reach.cell.length()), 0.0f);
		}
	}
	shore_reach_lock.lock();
	shore_reach = reach;
	shore_reach_lock.unlock();
}

// Metres from the outline of enclosed water, 0 on it and on open water.
float PhysXWaterSurface3D::_outline_distance(const Vector3 &p_world_pos) const {
	shore_reach_lock.lock();
	const ShoreReach reach = shore_reach;
	shore_reach_lock.unlock();
	if (reach.n == 0) {
		return 0.0f;
	}
	const Vector2 p(p_world_pos.x, p_world_pos.z);
	const Vector2 hi = reach.lo + reach.cell * reach.n;
	const Vector2 in = p.clamp(reach.lo, hi);
	const int x = CLAMP(int((in.x - reach.lo.x) / reach.cell.x), 0, reach.n - 1);
	const int z = CLAMP(int((in.y - reach.lo.y) / reach.cell.y), 0, reach.n - 1);
	return reach.away[z * reach.n + x] + float(p.distance_to(in));
}

// A place enclosed water can't get to: far from its outline, or on ground past the shore lower than the still level,
// which a rim keeps dry (inundation maps leave out low ground not connected to the water: NOAA, Detailed Method for
// Mapping Sea Level Rise Inundation, 2017). The square round a high lake also holds the valley below it.
bool PhysXWaterSurface3D::_off_its_shore(const Vector3 &p_world_pos, float p_away) const {
	if (p_away <= 0.0f) {
		return false;
	}
	if (p_away > MAX_SHORE) {
		return true;
	}
	const WorldGround *g = WorldContracts::ground();
	if (g == nullptr || !g->has_provider()) {
		return false;
	}
	const float ground = g->height_at(p_world_pos);
	// A lake up in a flood still marks the beach it covers.
	const float still = MIN(float(get_global_position().y + water_level), flood_base);
	return Math::is_finite(ground) && ground < still - 0.05f;
}

Vector4 PhysXWaterSurface3D::get_high_water_at(const Vector3 &p_world_pos) const {
	const Vector4 none(-Math::INF, -1.0f, 0.0f, 0.0f);
	if (!p_world_pos.is_finite() || !is_inside_tree()) {
		return none;
	}
	const int doy = WorldContracts::weather() ? WorldContracts::weather()->day_of_year() : 135;
	if (!level_from_flows && shore_waves) {
		// The sea's strandline: the still level plus the storm's run-up on the beach's slope there, swashing up it.
		const float reach = MAX(render_extent, 0.5f * MAX(active_domain_size.x, active_domain_size.y));
		if (Math::abs(p_world_pos.x - grid_center.x) > reach || Math::abs(p_world_pos.z - grid_center.y) > reach) {
			return none;
		}
		// Past the shore of enclosed water only as far as the swash runs up a beach of this slope.
		const float away = _outline_distance(p_world_pos);
		if (_off_its_shore(p_world_pos, away)) {
			return none;
		}
		Vector2 up(0.0f, 0.0f);
		float slope = 0.1f; // a typical sandy beach, when no ground answers
		const WorldGround *g = WorldContracts::ground();
		// The beach slope from the terrain's ground baked under the square (_bake_shore_ground(), every 2 m) where it
		// covers all four points: the run-up formula takes the foreshore's slope (Stockdon et al. 2006), a property of
		// the terrain, not of the prints and ripples on it, and the four ground reads per call were most of a flood
		// map's cost (every flood-map cell of every grass field asks). The deformed ground answers elsewhere.
		const float e_bake = 2.0f;
		float bx0, bx1, bz0, bz1;
		if (_shore_ground_at(p_world_pos.x + e_bake, p_world_pos.z, bx1) && _shore_ground_at(p_world_pos.x - e_bake, p_world_pos.z, bx0) &&
				_shore_ground_at(p_world_pos.x, p_world_pos.z + e_bake, bz1) && _shore_ground_at(p_world_pos.x, p_world_pos.z - e_bake, bz0) &&
				MAX(MAX(bx0, bx1), MAX(bz0, bz1)) < 1.0e4f) {
			up = Vector2(bx1 - bx0, bz1 - bz0) / (2.0f * e_bake);
			slope = up.length();
			up = slope > 1e-5f ? up / slope : Vector2();
		} else if (g != nullptr && g->has_provider()) {
			const float e = 2.0f;
			const float hx = g->height_at(p_world_pos + Vector3(e, 0, 0)) - g->height_at(p_world_pos - Vector3(e, 0, 0));
			const float hz = g->height_at(p_world_pos + Vector3(0, 0, e)) - g->height_at(p_world_pos - Vector3(0, 0, e));
			if (Math::is_finite(hx) && Math::is_finite(hz)) {
				up = Vector2(hx, hz) / (2.0f * e);
				slope = up.length();
				up = slope > 1e-5f ? up / slope : Vector2();
			}
		}
		const float level = get_global_position().y + water_level;
		bool lately;
		const float runup = _storm_runup(slope, lately);
		if (away * MAX(slope, 0.005f) > runup) {
			return none;
		}
		return Vector4(level + runup, lately ? float(flood_clock - sea_storm_t) : float(Math::posmod(doy - storm_day, 365)), up.x, up.y);
	}
	if (!Math::is_finite(flood_season) || Math::abs(p_world_pos.x - grid_center.x) > 0.5f * active_domain_size.x ||
			Math::abs(p_world_pos.z - grid_center.y) > 0.5f * active_domain_size.y) {
		return none;
	}
	if (_off_its_shore(p_world_pos, _outline_distance(p_world_pos))) {
		return none;
	}
	if (Math::is_finite(flood_storm) && flood_storm > flood_season && flood_clock - flood_storm_t < 365.0) {
		return Vector4(flood_storm, float(flood_clock - flood_storm_t), 0.0f, 0.0f);
	}
	return Vector4(flood_season, float(Math::posmod(doy - flood_peak_day, 365)), 0.0f, 0.0f);
}

void PhysXWaterSurface3D::_settle_level() {
	if (!level_from_flows || outflows.is_empty() || !is_inside_tree()) {
		return;
	}
	float q_in = catchment_inflow + rain_inflow;
	for (const Inflow &f : inflows) {
		q_in += f.discharge;
	}
	const float level = _level_for_inflow(q_in) - get_global_position().y;
	if (Math::abs(level - water_level) < 0.01f) {
		_flood_marks_update();
		return;
	}
	set_water_level(level);
	_flood_marks_update();
	for (const Outflow &f : outflows) {
		if (Object *o = ObjectDB::get_instance(ObjectID((uint64_t)f.owner))) {
			o->call_deferred(SNAME("rebuild"));
		}
	}
	for (const Inflow &f : inflows) {
		if (Object *o = ObjectDB::get_instance(ObjectID((uint64_t)f.owner))) {
			o->call_deferred(SNAME("rebuild"));
		}
	}
}

// A river's outflow as a turbulent plane jet (Rajaratnam 1976, Turbulent
// Jets): a potential core about 3 river widths long at the mouth speed, then a
// centreline speed falling as x^(-1/2) while its half-width grows by 0.1 per
// metre, a Gaussian profile across, and the bed's friction wearing it down
// over 2h / c_f in shallow water (Giger, Dracos and Jirka 1991). The plume is
// carried on top of the flow (the waves and foam ride it, floating bodies
// drift in it); the live water does not simulate it.
void PhysXWaterSurface3D::_bake_plumes() {
	const int n = grid_resolution;
	plume_cells.clear();
	if ((inflows.is_empty() && outflows.is_empty()) || n < 4) {
		_update_flow_material();
		return;
	}
	const float dx = active_domain_size.x / n;
	const float dz = active_domain_size.y / n;
	plume_cells.resize(n * n);
	Vector2 *out = plume_cells.ptrw();
	const bool has_depth = cell_depth.size() == n * n;
	auto depth_at_cell = [&](int x, int z) -> float {
		return has_depth ? cell_depth[z * n + x] : depth;
	};
	for (int i = 0; i < n * n; i++) {
		out[i] = Vector2();
	}
	for (const Inflow &f : inflows) {
		// Depth at the mouth, for its speed.
		const int mx = CLAMP((int)Math::floor(((f.at.x - grid_center.x) / active_domain_size.x + 0.5f) * n), 0, n - 1);
		const int mz = CLAMP((int)Math::floor(((f.at.z - grid_center.y) / active_domain_size.y + 0.5f) * n), 0, n - 1);
		const float h0 = CLAMP(depth_at_cell(mx, mz), 0.3f, 50.0f);
		const float u0 = MIN(f.discharge / (f.width * h0), 6.0f);
		const float core = 3.0f * f.width;
		const Vector2 dir(f.direction.x, f.direction.z);
		const Vector2 perp(-dir.y, dir.x);
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const float h = depth_at_cell(x, z);
				if (!(h > 0.05f)) {
					continue;
				}
				const Vector2 p(grid_center.x + (x + 0.5f - 0.5f * n) * dx - f.at.x, grid_center.y + (z + 0.5f - 0.5f * n) * dz - f.at.z);
				const float along = p.dot(dir);
				if (along < -0.5f * f.width || along > 80.0f * f.width) {
					continue;
				}
				const float across = p.dot(perp);
				const float a = MAX(along, 0.0f);
				const float half = 0.5f * f.width + 0.1f * MAX(a - core, 0.0f);
				const float um = u0 * (a < core ? 1.0f : Math::sqrt(core / a));
				const float cf = 9.81f * 0.03f * 0.03f / Math::pow(MAX(h, 0.1f), 1.0f / 3.0f);
				const float wear = Math::exp(-cf * a / (2.0f * MAX(h, 0.1f)));
				const float r = across / half;
				const float u = um * Math::exp(-0.693f * r * r) * wear * (along < 0.0f ? 1.0f + along / (0.5f * f.width) : 1.0f);
				// Spreading: a little outward with the growing width.
				out[z * n + x] += dir * u + perp * (u * 0.1f * CLAMP(r, -2.0f, 2.0f) * 0.5f);
			}
		}
	}
	// Outlets: the water converges on each sill as a sink in a half plane, Q / (pi r h) at distance r (potential
	// flow), up to the speed over the sill (critical depth, two thirds of the head).
	const float level_y = get_global_position().y + water_level;
	for (const Outflow &f : outflows) {
		const float head = level_y - f.crest;
		const float q = weir_discharge(f.coefficient, f.width, head);
		if (q <= 0.0f) {
			continue;
		}
		const float u_sill = q / (f.width * MAX(head * 2.0f / 3.0f, 0.02f));
		const Vector2 dir(f.direction.x, f.direction.z);
		const float reach = 40.0f * f.width;
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const float h = depth_at_cell(x, z);
				if (!(h > 0.05f)) {
					continue;
				}
				const Vector2 p(grid_center.x + (x + 0.5f - 0.5f * n) * dx - f.at.x, grid_center.y + (z + 0.5f - 0.5f * n) * dz - f.at.z);
				const float r = p.length();
				if (r > reach || r < 1e-3f) {
					continue;
				}
				// Only the lake side of the sill draws (the half plane behind it), fading in across the line.
				const float behind = CLAMP(-p.dot(dir) / (0.5f * f.width) + 0.5f, 0.0f, 1.0f);
				const float u = MIN(q / ((float)Math::PI * MAX(r, 0.5f * f.width) * h), u_sill) * behind * (1.0f - r / reach);
				out[z * n + x] -= p / r * u;
			}
		}
	}
	PackedByteArray bytes;
	bytes.resize(n * n * 8);
	float *b = (float *)bytes.ptrw();
	for (int i = 0; i < n * n; i++) {
		b[i * 2] = out[i].x;
		b[i * 2 + 1] = out[i].y;
	}
	Ref<Image> img = Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes);
	if (plume_texture.is_valid() && plume_texture->get_width() == n && plume_texture->get_height() == n) {
		plume_texture->update(img);
	} else {
		plume_texture = ImageTexture::create_from_image(img);
	}
	_update_flow_material();
}

Vector2 PhysXWaterSurface3D::_plume_at(float p_x, float p_z) const {
	const int n = grid_resolution;
	if (plume_cells.size() != n * n) {
		return Vector2();
	}
	const float gx = (p_x / active_domain_size.x + 0.5f) * n - 0.5f;
	const float gz = (p_z / active_domain_size.y + 0.5f) * n - 0.5f;
	if (gx < -0.5f || gz < -0.5f || gx > n - 0.5f || gz > n - 0.5f) {
		return Vector2();
	}
	const int x0 = CLAMP((int)Math::floor(gx), 0, n - 1);
	const int z0 = CLAMP((int)Math::floor(gz), 0, n - 1);
	const int x1 = MIN(x0 + 1, n - 1);
	const int z1 = MIN(z0 + 1, n - 1);
	const float fx = CLAMP(gx - x0, 0.0f, 1.0f);
	const float fz = CLAMP(gz - z0, 0.0f, 1.0f);
	const Vector2 *f = plume_cells.ptr();
	return f[z0 * n + x0].lerp(f[z0 * n + x1], fx).lerp(f[z1 * n + x0].lerp(f[z1 * n + x1], fx), fz);
}

// The flow over the simulated square, round dry ground and rocks (docs/ideas/water.md, step 3 research):
// a depth-averaged, incompressible, irrotational flow from a stream function psi, with
// u = (dpsi/dz, -dpsi/dx) / depth, so div(depth * u) = 0 (what flows in flows out) and
// div(grad(psi) / depth) = 0 (no eddies of its own). Dry cells are walls: each connected patch of
// them holds one psi value, the banks' fixed by the edge and an island's chosen so no net flow goes
// round it. Along the square's edge psi integrates the current's flux, its inflow and outflow scaled
// to match so the bake conserves the water. Solved once (SOR) per seabed or current change.
void PhysXWaterSurface3D::_bake_flow() {
	_bake_plumes();
	flow_cells.clear();
	flow_faces.clear();
	const int n = grid_resolution;
	if (current.length_squared() < 1e-10f || cell_depth.size() != n * n || n < 4) {
		if (current.length_squared() >= 1e-10f && cell_depth.is_empty() && n >= 4) {
			// No seabed: the same depth everywhere, the current straight through every face.
			flow_faces.resize(n * n * 4);
			float *q = flow_faces.ptrw();
			for (int i = 0; i < n * n; i++) {
				q[i * 4 + 0] = depth * current.x;
				q[i * 4 + 1] = depth * current.y;
				q[i * 4 + 2] = depth * current.x;
				q[i * 4 + 3] = depth * current.y;
			}
		}
		_send_flow_to_solver();
		_update_flow_material();
		return;
	}
	const float dx = active_domain_size.x / n;
	const float dz = active_domain_size.y / n;
	const float DRY = 0.05f; // m: shallower counts as ground
	const float MIN_DEPTH = 0.25f; // m: the depth the flow divides by, at least (no racing films)
	const int cells = n * n;
	LocalVector<float> h;
	h.resize(cells);
	for (int i = 0; i < cells; i++) {
		h[i] = cell_depth[i] > DRY ? CLAMP(cell_depth[i], MIN_DEPTH, 1000.0f) : 0.0f; // (a ray that found no floor reads as deep)
	}
	// Dry patches (4-connected): component id per dry cell, -1 wet.
	LocalVector<int> comp;
	comp.resize(cells);
	for (int i = 0; i < cells; i++) {
		comp[i] = -1;
	}
	int comp_count = 0;
	LocalVector<int> stack;
	for (int i = 0; i < cells; i++) {
		if (h[i] > 0.0f || comp[i] >= 0) {
			continue;
		}
		comp[i] = comp_count;
		stack.push_back(i);
		while (!stack.is_empty()) {
			const int c = stack[stack.size() - 1];
			stack.resize(stack.size() - 1);
			const int cx = c % n;
			const int cz = c / n;
			const int nb[4] = { cx > 0 ? c - 1 : -1, cx < n - 1 ? c + 1 : -1, cz > 0 ? c - n : -1, cz < n - 1 ? c + n : -1 };
			for (int k = 0; k < 4; k++) {
				if (nb[k] >= 0 && h[nb[k]] <= 0.0f && comp[nb[k]] < 0) {
					comp[nb[k]] = comp_count;
					stack.push_back(nb[k]);
				}
			}
		}
		comp_count++;
	}
	// Edge walk (counter-clockwise in index space), integrating the current's flux.
	LocalVector<int> ring;
	for (int x = 0; x < n; x++) {
		ring.push_back(x);
	}
	for (int z = 1; z < n; z++) {
		ring.push_back(z * n + n - 1);
	}
	for (int x = n - 2; x >= 0; x--) {
		ring.push_back((n - 1) * n + x);
	}
	for (int z = n - 2; z >= 1; z--) {
		ring.push_back(z * n);
	}
	const int rn = (int)ring.size();
	LocalVector<float> step;
	step.resize(rn);
	float pos_sum = 0.0f;
	float neg_sum = 0.0f;
	for (int r = 0; r < rn; r++) {
		const int a = ring[r];
		const int b = ring[(r + 1) % rn];
		const float ddx = (b % n - a % n) * dx;
		const float ddz = (b / n - a / n) * dz;
		const float hm = (h[a] > 0.0f && h[b] > 0.0f) ? 0.5f * (h[a] + h[b]) : 0.0f;
		step[r] = hm * (current.x * ddz - current.y * ddx);
		if (step[r] > 0.0f) {
			pos_sum += step[r];
		} else {
			neg_sum -= step[r];
		}
	}
	if (pos_sum <= 0.0f || neg_sum <= 0.0f) {
		_send_flow_to_solver();
		_update_flow_material(); // nothing flows in or out through wet edge cells
		return;
	}
	const float mean = 0.5f * (pos_sum + neg_sum);
	LocalVector<float> psi;
	psi.resize(cells);
	LocalVector<uint8_t> fixed;
	fixed.resize(cells);
	for (int i = 0; i < cells; i++) {
		psi[i] = 0.0f;
		fixed[i] = 0;
	}
	LocalVector<float> comp_value;
	LocalVector<uint8_t> comp_fixed;
	comp_value.resize(comp_count);
	comp_fixed.resize(comp_count);
	for (int c = 0; c < comp_count; c++) {
		comp_value[c] = 0.0f;
		comp_fixed[c] = 0;
	}
	float acc = 0.0f;
	for (int r = 0; r < rn; r++) {
		const int a = ring[r];
		psi[a] = acc;
		fixed[a] = 1;
		if (comp[a] >= 0 && !comp_fixed[comp[a]]) {
			comp_fixed[comp[a]] = 1; // a bank: the first edge value it touches (constant along a dry run)
			comp_value[comp[a]] = acc;
		}
		acc += step[r] * (step[r] > 0.0f ? mean / pos_sum : mean / neg_sum);
	}
	// Interior start: the uniform current's psi, so the solve only adds the bends.
	float ref_h = 0.0f;
	int ref_count = 0;
	for (int i = 0; i < cells; i++) {
		if (h[i] > 0.0f) {
			ref_h += h[i];
			ref_count++;
		}
	}
	ref_h = ref_count > 0 ? ref_h / ref_count : 1.0f;
	for (int z = 1; z < n - 1; z++) {
		for (int x = 1; x < n - 1; x++) {
			const int i = z * n + x;
			const float px = (x + 0.5f) * dx - 0.5f * active_domain_size.x;
			const float pz = (z + 0.5f) * dz - 0.5f * active_domain_size.y;
			psi[i] = ref_h * (current.x * pz - current.y * px) + psi[0] - ref_h * (current.x * (0.5f * dz - 0.5f * active_domain_size.y) - current.y * (0.5f * dx - 0.5f * active_domain_size.x));
		}
	}
	for (int i = 0; i < cells; i++) {
		if (comp[i] >= 0 && comp_fixed[comp[i]]) {
			psi[i] = comp_value[comp[i]];
		}
	}
	// div(grad(psi) / h) = 0; face conductances 1 / (mean depth) / spacing^2 (a face onto dry ground takes
	// the wet cell's own depth: the wall holds its patch's psi).
	const float wx = 1.0f / (dx * dx);
	const float wz = 1.0f / (dz * dz);
	if (bool(GLOBAL_GET("physics/physx_3d/water/multigrid_flow"))) {
		LocalVector<int> kind;
		LocalVector<int> island_of;
		LocalVector<float> fcx;
		LocalVector<float> fcz;
		kind.resize(cells);
		fcx.resize(cells);
		fcz.resize(cells);
		island_of.resize(comp_count);
		int islands = 0;
		for (int c = 0; c < comp_count; c++) {
			island_of[c] = comp_fixed[c] ? -1 : islands++;
		}
		auto conductance = [&](int p_a, int p_b, float p_w) -> float {
			if (h[p_a] > 0.0f && h[p_b] > 0.0f) {
				return p_w / (0.5f * (h[p_a] + h[p_b]));
			}
			if (h[p_a] > 0.0f || h[p_b] > 0.0f) {
				return p_w / MAX(h[p_a], h[p_b]);
			}
			return 0.0f;
		};
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const int i = z * n + x;
				if (fixed[i]) {
					kind[i] = FlowPoisson::FIXED;
				} else if (comp[i] >= 0) {
					kind[i] = island_of[comp[i]] >= 0 ? FlowPoisson::ISLAND + island_of[comp[i]] : FlowPoisson::FIXED;
				} else {
					kind[i] = FlowPoisson::UNKNOWN;
				}
				fcx[i] = x < n - 1 ? conductance(i, i + 1, wx) : 0.0f;
				fcz[i] = z < n - 1 ? conductance(i, i + n, wz) : 0.0f;
			}
		}
		FlowPoisson::solve(n, n, fcx, fcz, kind, islands, psi);
	} else {
		// SOR on div(grad(psi) / h) = 0; face weights 1 / (mean depth) / spacing^2.
		const float omega = 2.0f / (1.0f + Math::sin(Math::PI / n));
		const float tolerance = 1e-5f * mean; // float psi stalls near 1e-6 of its range
		struct IslandLink {
			int cell;
			int comp;
			float w;
		};
		LocalVector<IslandLink> island_links;
		for (int z = 1; z < n - 1; z++) {
			for (int x = 1; x < n - 1; x++) {
				const int i = z * n + x;
				if (fixed[i] || h[i] <= 0.0f) {
					continue;
				}
				const int nb[4] = { i - 1, i + 1, i - n, i + n };
				const float sw[4] = { wx, wx, wz, wz };
				for (int k = 0; k < 4; k++) {
					const int j = nb[k];
					if (h[j] <= 0.0f && comp[j] >= 0 && !comp_fixed[comp[j]]) {
						island_links.push_back({ i, comp[j], sw[k] / h[i] });
					}
				}
			}
		}
		LocalVector<float> comp_num;
		LocalVector<float> comp_den;
		comp_num.resize(comp_count);
		comp_den.resize(comp_count);
		for (int iter = 0; iter < 4000; iter++) {
			float max_change = 0.0f;
			for (int c = 0; c < comp_count; c++) {
				comp_num[c] = 0.0f;
				comp_den[c] = 0.0f;
			}
			for (int z = 1; z < n - 1; z++) {
				for (int x = 1; x < n - 1; x++) {
					const int i = z * n + x;
					if (fixed[i] || h[i] <= 0.0f) {
						continue;
					}
					const int nb[4] = { i - 1, i + 1, i - n, i + n };
					const float sw[4] = { wx, wx, wz, wz };
					float num = 0.0f;
					float den = 0.0f;
					for (int k = 0; k < 4; k++) {
						const int j = nb[k];
						// A wall face: the wet cell's own depth (the wall holds its patch's psi).
						const float hf = h[j] > 0.0f ? 0.5f * (h[i] + h[j]) : h[i];
						const float w = sw[k] / hf;
						num += w * psi[j];
						den += w;
					}
					if (!(den > 0.0f)) {
						continue;
					}
					const float target = num / den;
					const float change = omega * (target - psi[i]);
					psi[i] += change;
					max_change = MAX(max_change, Math::abs(change));
				}
			}
			// Islands: the value that sends no net flow round them (their wet neighbours' weighted mean, after
			// this sweep: Gauss-Seidel on the island's own unknown too, or the two fight and diverge).
			for (const IslandLink &l : island_links) {
				comp_num[l.comp] += l.w * psi[l.cell];
				comp_den[l.comp] += l.w;
			}
			for (int i = 0; i < cells; i++) {
				const int c = comp[i];
				if (c >= 0 && !comp_fixed[c] && comp_den[c] > 0.0f) {
					psi[i] = comp_num[c] / comp_den[c];
				}
			}
			if (max_change < tolerance && iter > 20) {
				break;
			}
		}
	}
	// Velocity per wet cell from central differences.
	const float max_speed = 4.0f * current.length();
	flow_cells.resize(cells);
	Vector2 *fw = flow_cells.ptrw();
	PackedByteArray bytes;
	bytes.resize(cells * 2 * sizeof(float));
	float *bw = (float *)bytes.ptrw();
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			Vector2 u;
			if (h[i] > 0.0f) {
				const int xl = MAX(x - 1, 0), xr = MIN(x + 1, n - 1);
				const int zl = MAX(z - 1, 0), zr = MIN(z + 1, n - 1);
				const float dpsi_dz = (psi[zr * n + x] - psi[zl * n + x]) / ((zr - zl) * dz);
				const float dpsi_dx = (psi[z * n + xr] - psi[z * n + xl]) / ((xr - xl) * dx);
				u = Vector2(dpsi_dz, -dpsi_dx) / h[i];
				if (!u.is_finite()) {
					u = Vector2();
				} else if (u.length() > max_speed) {
					u = u.normalized() * max_speed;
				}
			}
			fw[i] = u;
			bw[i * 2] = u.x;
			bw[i * 2 + 1] = u.y;
		}
	}
	// Face fluxes for the live water (water_ripple.glsl): psi at cell corners, differenced along each
	// face, so every cell's in and out sum to exactly zero. A corner touching dry ground takes that
	// ground's psi, so no water crosses a bank or a rock.
	{
		LocalVector<float> corner;
		corner.resize((n + 1) * (n + 1));
		for (int j = 0; j <= n; j++) {
			for (int i = 0; i <= n; i++) {
				float sum = 0.0f;
				float dry_psi = 0.0f;
				bool dry = false;
				for (int k = 0; k < 4; k++) {
					const int cx = CLAMP(i - 1 + (k & 1), 0, n - 1);
					const int cz = CLAMP(j - 1 + (k >> 1), 0, n - 1);
					const int c = cz * n + cx;
					if (h[c] <= 0.0f && !dry) {
						dry = true;
						dry_psi = psi[c];
					}
					sum += psi[c];
				}
				corner[j * (n + 1) + i] = dry ? dry_psi : 0.25f * sum;
			}
		}
		auto at = [&](int i, int j) { return corner[j * (n + 1) + i]; };
		flow_faces.resize(cells * 4);
		float *q = flow_faces.ptrw();
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const int i = z * n + x;
				q[i * 4 + 0] = (at(x + 1, z + 1) - at(x + 1, z)) / dz; // +x face: dpsi/dz
				q[i * 4 + 1] = -(at(x + 1, z + 1) - at(x, z + 1)) / dx; // +z face: -dpsi/dx
				q[i * 4 + 2] = (at(x, z + 1) - at(x, z)) / dz; // -x face
				q[i * 4 + 3] = -(at(x + 1, z) - at(x, z)) / dx; // -z face
			}
		}
		for (int k = 0; k < (int)flow_faces.size(); k++) {
			if (!Math::is_finite(q[k])) {
				q[k] = 0.0f;
			}
		}
	}
	_send_flow_to_solver();
	flow_image = Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes);
	if (flow_texture.is_valid() && flow_texture->get_width() == n && flow_texture->get_height() == n) {
		flow_texture->update(flow_image);
	} else {
		flow_texture = ImageTexture::create_from_image(flow_image);
	}
	_update_flow_material();
}

Vector2 PhysXWaterSurface3D::_flow_at(float p_x, float p_z) const {
	const Vector2 live = (live_flow ? _live_flow_at(p_x, p_z) : Vector2()) + _plume_at(p_x, p_z);
	if (flow_cells.is_empty()) {
		return current + live;
	}
	const int n = grid_resolution;
	const float gx = (p_x / active_domain_size.x + 0.5f) * n - 0.5f;
	const float gz = (p_z / active_domain_size.y + 0.5f) * n - 0.5f;
	const int x0 = CLAMP((int)Math::floor(gx), 0, n - 1);
	const int z0 = CLAMP((int)Math::floor(gz), 0, n - 1);
	const int x1 = MIN(x0 + 1, n - 1);
	const int z1 = MIN(z0 + 1, n - 1);
	const float fx = CLAMP(gx - x0, 0.0f, 1.0f);
	const float fz = CLAMP(gz - z0, 0.0f, 1.0f);
	const Vector2 *f = flow_cells.ptr();
	const Vector2 v = f[z0 * n + x0].lerp(f[z0 * n + x1], fx).lerp(f[z1 * n + x0].lerp(f[z1 * n + x1], fx), fz);
	const float out = Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(p_x / active_domain_size.x), Math::abs(p_z / active_domain_size.y))));
	return (v + live).lerp(current, out);
}

// The shader's flow_hash() / flow_value_noise(), for the same phase noise on the CPU.
static float _flow_hash(float p_x, float p_y) {
	auto fract = [](float v) { return v - Math::floor(v); };
	float x = fract(p_x * 0.1031f), y = fract(p_y * 0.1031f), z = fract(p_x * 0.1031f);
	const float d = x * (y + 33.33f) + y * (z + 33.33f) + z * (x + 33.33f);
	x += d;
	y += d;
	z += d;
	return fract((x + y) * z);
}

static float _flow_value_noise(float p_x, float p_y) {
	const float ix = Math::floor(p_x), iy = Math::floor(p_y);
	const float fx = p_x - ix, fy = p_y - iy;
	const float ux = fx * fx * (3.0f - 2.0f * fx), uy = fy * fy * (3.0f - 2.0f * fy);
	return Math::lerp(Math::lerp(_flow_hash(ix, iy), _flow_hash(ix + 1.0f, iy), ux),
			Math::lerp(_flow_hash(ix, iy + 1.0f), _flow_hash(ix + 1.0f, iy + 1.0f), ux), uy);
}

float PhysXWaterSurface3D::_flow_phases(float p_x, float p_z, Vector2 &r_offset_a, Vector2 &r_offset_b) const {
	const Vector2 f = _flow_at(p_x, p_z);
	r_offset_a = Vector2();
	r_offset_b = Vector2();
	if (f.length_squared() < 1e-8f) {
		return 1.0f;
	}
	const float wx = p_x + grid_center.x, wz = p_z + grid_center.y;
	const float t = (float)Math::fmod(water_time, 3600.0) / MAX(flow_period, 0.05f) + _flow_value_noise(wx * 0.05f, wz * 0.05f);
	const float pa = t - Math::floor(t);
	const float pb = (t + 0.5f) - Math::floor(t + 0.5f);
	r_offset_a = f * ((pa - 0.5f) * flow_period);
	r_offset_b = f * ((pb - 0.5f) * flow_period);
	return 1.0f - Math::abs(1.0f - 2.0f * pa);
}

// The CPU twin of the shader's tb_tex() (tiling and blending, Heitz and Neyret 2018): a wave tile read at world (x, z),
// the tile shifted by a random offset at each corner of the triangle around it, blended over sqrt(sum w^2), so the
// heights a boat rides are the ones drawn. Same lattice, hash and weights as the shader.
static Vector2 _tb_offset(int p_x, int p_y) {
	uint32_t qx = (uint32_t)(p_x + 32768);
	uint32_t qy = (uint32_t)(p_y + 32768);
	uint32_t h = (qx * 1597334677u) ^ (qy * 3812015801u);
	h = (h ^ (h >> 16u)) * 2246822519u;
	h = (h ^ (h >> 13u)) * 3266489917u;
	h ^= h >> 16u;
	return Vector2((float)(h & 65535u), (float)(h >> 16u)) * (1.0f / 65536.0f);
}

float PhysXWaterSurface3D::_tile_blend_sample(const float *p_grid, int p_n, Vector2 p_domain, float p_world_x, float p_world_z) const {
	// The finest cascade only, as the shader (the swell cascades are not blended).
	if (!wave_tile_breakup || p_domain.x > cached_ocean_domain.x * 1.01f) {
		return _bilinear_read(p_grid, _bilinear_cell(p_n, p_domain, p_world_x, p_world_z, true), WaterOceanGrid::STRIDE);
	}
	// uv as the shader has it (world / domain + 0.5), on the lattice of TB_LATTICE = 2 rows per tile.
	const float px = (p_world_x / p_domain.x + 0.5f) * 2.0f;
	const float py = (p_world_z / p_domain.y + 0.5f) * 2.0f;
	const float skx = px - py * 0.57735027f;
	const float sky = py * 1.15470054f;
	const int bx = (int)Math::floor(skx);
	const int by = (int)Math::floor(sky);
	const float fx = skx - bx;
	const float fy = sky - by;
	const float z = 1.0f - fx - fy;
	int vx[3], vy[3];
	float w[3];
	if (z > 0.0f) {
		w[0] = z, w[1] = fy, w[2] = fx;
		vx[0] = bx, vy[0] = by, vx[1] = bx, vy[1] = by + 1, vx[2] = bx + 1, vy[2] = by;
	} else {
		w[0] = -z, w[1] = 1.0f - fy, w[2] = 1.0f - fx;
		vx[0] = bx + 1, vy[0] = by + 1, vx[1] = bx + 1, vy[1] = by, vx[2] = bx, vy[2] = by + 1;
	}
	float sum = 0.0f;
	for (int i = 0; i < 3; i++) {
		const Vector2 o = _tb_offset(vx[i], vy[i]) * p_domain;
		sum += w[i] * _bilinear_read(p_grid, _bilinear_cell(p_n, p_domain, p_world_x + o.x, p_world_z + o.y, true), WaterOceanGrid::STRIDE);
	}
	return sum / Math::sqrt(MAX(w[0] * w[0] + w[1] * w[1] + w[2] * w[2], 1e-6f));
}

float PhysXWaterSurface3D::_ocean_flow_sample(const float *p_grid, float p_x, float p_z, float p_weight, const Vector2 &p_offset_a, const Vector2 &p_offset_b, int p_n, Vector2 p_domain) const {
	const float wx = p_x + grid_center.x, wz = p_z + grid_center.y;
	const float a = _tile_blend_sample(p_grid, p_n, p_domain, wx - p_offset_a.x, wz - p_offset_a.y);
	if (p_weight >= 1.0f) {
		return a;
	}
	return a * p_weight + _tile_blend_sample(p_grid, p_n, p_domain, wx - p_offset_b.x, wz - p_offset_b.y) * (1.0f - p_weight);
}

Vector2 PhysXWaterSurface3D::_tile_blend_sample2(const float *p_a, const float *p_b, int p_n, Vector2 p_domain, float p_world_x, float p_world_z) const {
	if (!wave_tile_breakup || p_domain.x > cached_ocean_domain.x * 1.01f) {
		const _BilinearCell c = _bilinear_cell(p_n, p_domain, p_world_x, p_world_z, true);
		return Vector2(_bilinear_read(p_a, c, WaterOceanGrid::STRIDE), _bilinear_read(p_b, c, WaterOceanGrid::STRIDE));
	}
	// As _tile_blend_sample(), term by term.
	const float px = (p_world_x / p_domain.x + 0.5f) * 2.0f;
	const float py = (p_world_z / p_domain.y + 0.5f) * 2.0f;
	const float skx = px - py * 0.57735027f;
	const float sky = py * 1.15470054f;
	const int bx = (int)Math::floor(skx);
	const int by = (int)Math::floor(sky);
	const float fx = skx - bx;
	const float fy = sky - by;
	const float z = 1.0f - fx - fy;
	int vx[3], vy[3];
	float w[3];
	if (z > 0.0f) {
		w[0] = z, w[1] = fy, w[2] = fx;
		vx[0] = bx, vy[0] = by, vx[1] = bx, vy[1] = by + 1, vx[2] = bx + 1, vy[2] = by;
	} else {
		w[0] = -z, w[1] = 1.0f - fy, w[2] = 1.0f - fx;
		vx[0] = bx + 1, vy[0] = by + 1, vx[1] = bx + 1, vy[1] = by, vx[2] = bx, vy[2] = by + 1;
	}
	float sum_a = 0.0f;
	float sum_b = 0.0f;
	for (int i = 0; i < 3; i++) {
		const Vector2 o = _tb_offset(vx[i], vy[i]) * p_domain;
		const _BilinearCell c = _bilinear_cell(p_n, p_domain, p_world_x + o.x, p_world_z + o.y, true);
		sum_a += w[i] * _bilinear_read(p_a, c, WaterOceanGrid::STRIDE);
		sum_b += w[i] * _bilinear_read(p_b, c, WaterOceanGrid::STRIDE);
	}
	const float norm = Math::sqrt(MAX(w[0] * w[0] + w[1] * w[1] + w[2] * w[2], 1e-6f));
	return Vector2(sum_a / norm, sum_b / norm);
}

Vector2 PhysXWaterSurface3D::_ocean_flow_sample2(const float *p_a, const float *p_b, float p_x, float p_z, float p_weight, const Vector2 &p_offset_a, const Vector2 &p_offset_b, int p_n, Vector2 p_domain) const {
	const float wx = p_x + grid_center.x, wz = p_z + grid_center.y;
	const Vector2 a = _tile_blend_sample2(p_a, p_b, p_n, p_domain, wx - p_offset_a.x, wz - p_offset_a.y);
	if (p_weight >= 1.0f) {
		return a;
	}
	const Vector2 b = _tile_blend_sample2(p_a, p_b, p_n, p_domain, wx - p_offset_b.x, wz - p_offset_b.y);
	return Vector2(a.x * p_weight + b.x * (1.0f - p_weight), a.y * p_weight + b.y * (1.0f - p_weight));
}

Vector3 PhysXWaterSurface3D::sample_flow(Vector3 p_world_pos) const {
	if (live_flow && is_wet(p_world_pos)) {
		_note_read();
	}
	return _own_flow(p_world_pos);
}

Vector3 PhysXWaterSurface3D::_own_flow(const Vector3 &p_world_pos) const {
	if (!is_wet(p_world_pos)) {
		return Vector3();
	}
	const float x = p_world_pos.x - grid_center.x;
	const float z = p_world_pos.z - grid_center.y;
	const Vector2 f = _flow_at(x, z);
	return Vector3(f.x, 0.0f, f.y);
}

void PhysXWaterSurface3D::set_choppiness(float p_choppiness) {
	choppiness = MAX(p_choppiness, 0.0f);
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("choppiness", choppiness);
	}
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
}

void PhysXWaterSurface3D::set_foam_enabled(bool p_enabled) {
	foam_enabled = p_enabled;
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("foam_crest_threshold", foam_enabled ? _live_foam_threshold() : -100.0f);
	}
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
}

void PhysXWaterSurface3D::set_shore_undertow(float p_speed) {
	shore_undertow = MAX(p_speed, 0.0f);
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
}

void PhysXWaterSurface3D::set_swash_run_up(float p_height) {
	swash_run_up = MAX(p_height, 0.0f);
	solver.set_swash_settings(swash_run_up, swash_drain_speed, wet_sand_dry_time);
}

void PhysXWaterSurface3D::set_swash_drain_speed(float p_speed) {
	swash_drain_speed = MAX(p_speed, 0.01f);
	solver.set_swash_settings(swash_run_up, swash_drain_speed, wet_sand_dry_time);
}

void PhysXWaterSurface3D::set_contact_wetness(bool p_enabled) {
	contact_wetness = p_enabled;
	if (!p_enabled) {
		solver.set_wetness_readback(false);
	}
}

// Where the sea reached, into the weather's contact wetness (WeatherMap3D): the swash's wet sand on the ripple
// grid, read back from the GPU every few steps, over land and still water shallower than half a metre (deeper
// cells are skipped, so piers and hulls over open water are not wetted from below).
void PhysXWaterSurface3D::_wet_ground() {
#ifdef MODULE_WEATHER_ENABLED
	WeatherMap3D *weather = WeatherMap3D::get_active();
	const bool want = contact_wetness && weather != nullptr && weather->is_contact_wetness_enabled() && !Engine::get_singleton()->is_editor_hint();
	solver.set_wetness_readback(want || swash_queried.is_set());
	if (!want || cell_depth.is_empty()) {
		return; // (constant depth everywhere: no shore)
	}
	Vector<float> wet;
	int n = 0;
	uint64_t serial = 0;
	if (!solver.get_wetness_grid(wet, n, serial) || serial == contact_wet_serial || cell_depth.size() != n * n) {
		return;
	}
	contact_wet_serial = serial;
	contact_wet_cells.resize(n * n);
	float *cw = contact_wet_cells.ptrw();
	const float *w = wet.ptr();
	const float *d = cell_depth.ptr();
	bool any = false;
	for (int i = 0; i < n * n; i++) {
		// Faded over the grid's outer eighth, so the wet band does not end in a straight line at its edge.
		const int x = i % n;
		const int z = i / n;
		const float edge = MIN(MIN(x, n - 1 - x), MIN(z, n - 1 - z)) / MAX(0.125f * n, 1.0f);
		cw[i] = d[i] <= 0.5f ? CLAMP(w[i], 0.0f, 1.0f) * MIN(edge, 1.0f) : 0.0f;
		any = any || cw[i] > 0.0f;
	}
	if (any) {
		weather->add_contact_wetness_cells(cw, n, n, Rect2(grid_center - 0.5f * active_domain_size, active_domain_size));
	}
#else
	solver.set_wetness_readback(swash_queried.is_set());
#endif
}

void PhysXWaterSurface3D::set_wet_sand_dry_time(float p_seconds) {
	wet_sand_dry_time = MAX(p_seconds, 0.1f);
	solver.set_swash_settings(swash_run_up, swash_drain_speed, wet_sand_dry_time);
}

void PhysXWaterSurface3D::set_open_sea_beyond(bool p_open) {
	open_sea_beyond = p_open;
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("open_sea_beyond", open_sea_beyond);
	}
}

void PhysXWaterSurface3D::set_contact_foam(bool p_enabled) {
	contact_foam = p_enabled;
	contact_map.cancel();
	contact_dirty = true;
	_push_contact_foam();
}

void PhysXWaterSurface3D::set_contact_foam_mask(uint32_t p_mask) {
	contact_foam_mask = p_mask;
	remeasure_contact_foam();
}

void PhysXWaterSurface3D::set_contact_foam_width(float p_width) {
	contact_foam_width = MAX(p_width, 0.0f);
	_push_contact_foam();
}

void PhysXWaterSurface3D::set_contact_foam_strength(float p_strength) {
	contact_foam_strength = CLAMP(p_strength, 0.0f, 1.0f);
	_push_contact_foam();
}

void PhysXWaterSurface3D::set_contact_foam_depth(float p_depth) {
	contact_foam_depth = MAX(p_depth, 0.0f);
	remeasure_contact_foam();
}

void PhysXWaterSurface3D::set_contact_foam_extent(float p_extent) {
	contact_foam_extent = MAX(p_extent, 8.0f);
	remeasure_contact_foam();
}

void PhysXWaterSurface3D::remeasure_contact_foam() {
	contact_map.cancel();
	contact_dirty = true;
}

void PhysXWaterSurface3D::_push_shore_wave_activity() {
	if (water_material.is_null()) {
		return;
	}
	// The wind sea's significant height (as _push_contact_foam()), scaled as the spectrum is: no wind, no swash,
	// so no rim of foam along the edge. A still pool's whole surface sat inside the rim's band and drew as a
	// white mottle.
	float hs = 0.0f;
	if (wind_speed > 0.0f) {
		hs = MIN(0.21f * wind_speed * wind_speed / 9.81f, 0.0016f * wind_speed * Math::sqrt(get_effective_fetch() / 9.81f));
	}
	const float activity = Math::smoothstep(0.02f, 0.15f, hs * wave_amplitude);
	if (activity != shore_wave_activity_sent) {
		shore_wave_activity_sent = activity;
		water_material->set_shader_parameter("shore_wave_activity", activity);
	}
}

// The direction the waves travel and their dominant wavelength (m): the wind sea and the remote swell weighted by
// their variance; the wavelength of the more energetic system's peak (deep water, L = g T^2 / 2 pi).
Vector2 PhysXWaterSurface3D::_wave_travel(float *r_lambda) const {
	const float g = 9.81f;
	const float u = MAX(wind_speed, 0.5f);
	const float fetch_m = MAX(get_effective_fetch(), 1.0f);
	const float hs_wind = MIN(0.21f * u * u / g, 0.0016f * u * Math::sqrt(fetch_m / g)) * wave_amplitude;
	const Vector4 rs = _remote_swell();
	const Vector2 wd = wind_direction.length_squared() > 1e-6f ? wind_direction.normalized() : Vector2(1, 0);
	Vector2 t = wd * hs_wind * hs_wind + Vector2(rs.z, rs.w) * rs.x * rs.x;
	t = t.length_squared() > 1e-8f ? t.normalized() : wd;
	if (r_lambda != nullptr) {
		const float wp = 22.0f * Math::pow(g * g / (u * fetch_m), 1.0f / 3.0f); // the JONSWAP peak (rad/s)
		const float tp = rs.x > hs_wind ? rs.y : Math::TAU / wp;
		*r_lambda = MAX(g * tp * tp / Math::TAU, 1.0f);
	}
	return t;
}

bool PhysXWaterSurface3D::_obstacle_texel(float p_wx, float p_wz, Color &r_c) const {
	if (obstacle_res <= 0 || obstacle_pixels.size() < obstacle_res * obstacle_res * 4) {
		return false;
	}
	const float u = (p_wx - obstacle_center.x) / obstacle_extent + 0.5f;
	const float v = (p_wz - obstacle_center.y) / obstacle_extent + 0.5f;
	if (u <= 0.0f || v <= 0.0f || u >= 1.0f || v >= 1.0f) {
		return false;
	}
	const int x = CLAMP(int(u * obstacle_res), 0, obstacle_res - 1);
	const int y = CLAMP(int(v * obstacle_res), 0, obstacle_res - 1);
	const uint8_t *c = obstacle_pixels.ptr() + (y * obstacle_res + x) * 4;
	r_c = Color(c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, c[3] / 255.0f);
	return true;
}

// The lee's wave-height factor at a world point (1 in the open and outside the map), as the shader's fade_r() takes it.
float PhysXWaterSurface3D::_obstacle_lee_at(float p_wx, float p_wz) const {
	Color c;
	if (!wave_shelter || !contact_foam || !_obstacle_texel(p_wx, p_wz, c)) {
		return 1.0f;
	}
	const float u = (p_wx - obstacle_center.x) / obstacle_extent;
	const float v = (p_wz - obstacle_center.y) / obstacle_extent;
	const float inside = Math::smoothstep(0.0f, 0.05f, 0.5f - MAX(Math::abs(u), Math::abs(v)));
	return Math::lerp(1.0f, c.a, inside);
}

// The reflected waves at a world point (the shader's reflect_at()): their share (0 where none) and the mirror image
// of the point behind the face, where the incident sea is read.
float PhysXWaterSurface3D::_obstacle_reflect_at(float p_wx, float p_wz, Vector2 &r_mirror) const {
	Color c;
	if (wave_reflection <= 0.0f || !contact_foam || !_obstacle_texel(p_wx, p_wz, c)) {
		return 0.0f;
	}
	const float d = c.r * WaterContactMap::RANGE;
	if (d <= 0.02f) {
		return 0.0f;
	}
	const float e = obstacle_extent / obstacle_res;
	Color cx0, cx1, cz0, cz1;
	if (!_obstacle_texel(p_wx + e, p_wz, cx1) || !_obstacle_texel(p_wx - e, p_wz, cx0) || !_obstacle_texel(p_wx, p_wz + e, cz1) || !_obstacle_texel(p_wx, p_wz - e, cz0)) {
		return 0.0f;
	}
	Vector2 g(cx1.r - cx0.r, cz1.r - cz0.r);
	if (g.length_squared() < 1e-10f) {
		return 0.0f;
	}
	const Vector2 n = g.normalized();
	r_mirror = Vector2(p_wx, p_wz) - n * (2.0f * d);
	const float u = (p_wx - obstacle_center.x) / obstacle_extent;
	const float v = (p_wz - obstacle_center.y) / obstacle_extent;
	const float inside = Math::smoothstep(0.0f, 0.05f, 0.5f - MAX(Math::abs(u), Math::abs(v)));
	return wave_reflection * Math::smoothstep(0.5f, 0.9f, c.g) * (1.0f - Math::smoothstep(0.5f * WaterContactMap::RANGE, WaterContactMap::RANGE, d)) * inside;
}

void PhysXWaterSurface3D::set_wave_reflection(float p_coefficient) {
	wave_reflection = CLAMP(p_coefficient, 0.0f, 1.0f);
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("wave_reflection", wave_reflection);
	}
}

void PhysXWaterSurface3D::set_wave_shelter(bool p_enabled) {
	wave_shelter = p_enabled;
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("wave_shelter", wave_shelter);
	}
	contact_dirty = true; // rebuilt with the next measure
}

void PhysXWaterSurface3D::_push_contact_foam() {
	if (water_material.is_null()) {
		return;
	}
	const bool on = contact_foam && contact_shown && contact_texture.is_valid();
	_set_shader_feature(SHADER_FEATURE_CONTACT_FOAM, on && contact_map.get_map().any);
	water_material->set_shader_parameter("contact_foam_on", on);
	if (!on) {
		return;
	}
	water_material->set_shader_parameter("contact_foam_tex", contact_texture);
	water_material->set_shader_parameter("contact_center", obstacle_center);
	water_material->set_shader_parameter("contact_extent", obstacle_extent);
	water_material->set_shader_parameter("contact_foam_width", contact_foam_width);
	water_material->set_shader_parameter("contact_foam_strength", contact_foam_strength);
	// The sea's significant height: fully developed (Pierson-Moskowitz, 0.21 U^2 / g) or fetch limited (JONSWAP,
	// 0.0016 U sqrt(F / g)), whichever is lower.
	const float u = MAX(wind_speed, 0.5f);
	const float hs_wind = MIN(0.21f * u * u / 9.81f, 0.0016f * u * Math::sqrt(get_effective_fetch() / 9.81f));
	// With the remote swell: the two systems' variances add (Hs = 4 sqrt(m0)).
	const float hs_swell = _remote_swell().x;
	const float hs = Math::sqrt(hs_wind * hs_wind + hs_swell * hs_swell);
	water_material->set_shader_parameter("contact_wave_height", MAX(hs, 0.1f));
	water_material->set_shader_parameter("wave_reflection", wave_reflection);
	water_material->set_shader_parameter("wave_shelter", wave_shelter);
}

void PhysXWaterSurface3D::_update_contact_foam() {
	if (!contact_foam || !is_inside_tree()) {
		return;
	}
	WaterContactMap::Waves waves;
	waves.travel = _wave_travel(&waves.lambda);
	waves.shelter = wave_shelter;
	Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (cam == nullptr) {
		return;
	}
	const float level = get_global_position().y + _level();
	const Vector3 eye = cam->get_global_position();
	// Re-centred in eighths of the square, a little ahead of the camera along its view (what it looks at).
	Vector3 fwd = -cam->get_global_transform().basis.get_column(2);
	fwd.y = 0.0f;
	const float ahead = fwd.length() > 1e-3f ? contact_foam_extent * 0.2f : 0.0f;
	const Vector2 focus = Vector2(eye.x, eye.z) + (ahead > 0.0f ? Vector2(fwd.x, fwd.z).normalized() * ahead : Vector2());
	const float snap = contact_foam_extent / 8.0f;
	const Vector2 c = (focus / snap).round() * snap;
	if (contact_settle_ticks > 0 && --contact_settle_ticks == 0) {
		contact_dirty = true;
	}
	if (!contact_map.is_busy()) {
		// Water that lies nowhere in the square (a lake in the next valley) has nothing to draw from it.
		contact_away = !_drawn_within(c, contact_foam_extent * 0.5f + snap);
		if (contact_away) {
			perf_feature_add(PERF_CONTACT_MAPS_FAR, c != contact_away_at);
			contact_away_at = c;
			contact_spread = true;
			return;
		}
		const WaterContactMap::Map &last = contact_map.get_map();
		if (!contact_dirty && contact_shown && c == last.center) {
			// The lee follows the waves: worked out again when they turn or lengthen (a weather change).
			if (waves.travel.dot(last.waves.travel) >= 0.996f && Math::abs(waves.lambda - last.waves.lambda) <= 0.15f * last.waves.lambda) {
				return;
			}
			contact_map.rebuild_lee(waves);
			return;
		}
		contact_dirty = false;
		// 0.25 m cells.
		const int res = CLAMP(int(Math::round(contact_foam_extent / 0.25f)), 64, 1024);
		contact_map.begin(c, contact_foam_extent, res, level, contact_foam_depth, contact_foam_mask);
	}
	PhysicsDirectSpaceState3D *space = get_world_3d().is_valid() ? get_world_3d()->get_direct_space_state() : nullptr;
	// Some short rays a tick, then a worker: a move never stalls a frame (the old map holds meanwhile). One water casts
	// at a time, as all of them move their square at the same places. A camera that has left the square being measured
	// again already is fast: more rays then. Only water the scene starts at has its first map at once.
	const bool now = !contact_shown && !contact_spread;
	if (contact_map.is_casting() && !now) {
		static uint64_t cast_tick = UINT64_MAX;
		const uint64_t tick = Engine::get_singleton()->get_physics_frames();
		if (cast_tick == tick) {
			return;
		}
		cast_tick = tick;
	}
	if (!contact_map.step(space, c == contact_map.get_measured_center() ? 1024 : 4096, waves, now)) {
		return;
	}
	const WaterContactMap::Map &map = contact_map.get_map();
	_breakers_join(); // (the lips' build reads it)
	obstacle_pixels = map.pixels;
	obstacle_res = map.resolution;
	obstacle_center = map.center;
	obstacle_extent = map.extent;
	Ref<Image> img = Image::create_from_data(obstacle_res, obstacle_res, false, Image::FORMAT_RGBA8, obstacle_pixels);
	if (contact_texture.is_valid() && contact_texture->get_width() == obstacle_res && contact_texture->get_height() == obstacle_res) {
		contact_texture->update(img);
	} else {
		contact_texture = ImageTexture::create_from_image(img);
	}
	contact_shown = true;
	_push_contact_foam();
}

// Whether the drawn surface reaches into the square of p_half metres round p_center (world xz).
bool PhysXWaterSurface3D::_drawn_within(const Vector2 &p_center, float p_half) const {
	if (surface_mesh.is_null() && render_extent > MAX(ocean_domain_size.x, ocean_domain_size.y)) {
		return true; // the open sea's mesh goes with the camera
	}
	const Vector2 drawn = surface_mesh.is_null() ? ocean_domain_size : active_domain_size; // (as _build() sizes the mesh)
	const Vector2 gap = (p_center - grid_center).abs() - drawn * 0.5f;
	return MAX(gap.x, gap.y) < p_half;
}

void PhysXWaterSurface3D::set_shore_foam_band(float p_depth) {
	shore_foam_band = MAX(p_depth, 0.0f);
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
}

void PhysXWaterSurface3D::set_foam_threshold(float p_threshold) {
	foam_threshold = p_threshold;
	whitecap_threshold = p_threshold; // the steering starts again from here
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("foam_crest_threshold", foam_enabled ? _live_foam_threshold() : -100.0f);
	}
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
}

void PhysXWaterSurface3D::set_whitecap_auto(bool p_auto) {
	whitecap_auto = p_auto;
	whitecap_threshold = foam_threshold;
	whitecap_clock = -1.0;
	whitecap_fit_wind = -1.0f;
	_push_foam_settings();
}

void PhysXWaterSurface3D::set_whitecap_cover_scale(float p_scale) {
	whitecap_cover_scale = MAX(p_scale, 0.0f);
}

// Monahan and O'Muircheartaigh (1980), the fit to all their open-ocean
// photographs: W = 3.84e-6 U10^3.41, U10 the wind 10 m up in m/s.
float PhysXWaterSurface3D::get_whitecap_target_cover() const {
	return MIN(3.84e-6f * Math::pow(MAX(wind_speed, 0.0f), 3.41f) * whitecap_cover_scale, 0.5f);
}

// The threshold, the material's crest threshold and every cascade's foam
// pass, all from one place.
void PhysXWaterSurface3D::_push_foam_settings() {
	const float th = _live_foam_threshold();
	whitecap_pushed = th;
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("foam_crest_threshold", foam_enabled ? th : -100.0f);
	}
	solver.set_foam_settings(foam_enabled, choppiness, th, foam_persistence, shore_foam_band, shore_undertow);
	for (WaveCascade *c : extra_cascades) {
		c->solver.set_foam_settings(foam_enabled, choppiness, th, foam_persistence, shore_foam_band, shore_undertow);
	}
}

// Steers the foam threshold so the whitecap cover follows the wind. The
// cover is each cascade's mean foam read back from its foam pass; the
// cascades draw their foam on top of each other (max), so for independent
// fields the share left clear is the product of each one's. An integral
// controller in log cover: the cover spans decades with the wind (0.1% to
// 10%), and a threshold step changes it by a factor, not an amount.
void PhysXWaterSurface3D::_steer_whitecaps() {
	const float c0 = foam_enabled ? solver.get_foam_cover() : -1.0f;
	if (c0 < 0.0f) {
		whitecap_measured = -1.0f;
		whitecap_clock = -1.0;
		return;
	}
	double clear = 1.0 - c0;
	for (WaveCascade *c : extra_cascades) {
		const float ci = c->solver.get_foam_cover();
		if (ci >= 0.0f) {
			clear *= 1.0 - ci;
		}
	}
	whitecap_measured = (float)(1.0 - clear);
	if (!whitecap_auto) {
		whitecap_clock = -1.0;
		return;
	}
	// Feedforward from the wind (the threshold that holds Monahan's cover on the bench sea, 15 Nov: 0.73 at
	// 6 m/s to 0.82 at 22 m/s, near linear), so a sea that starts or turns stormy starts near its answer.
	// The measured cover is the persistent foam, which fills toward its steady state as 1 - exp(-t / persistence)
	// after a start or a big change: steering on the raw reading while it fills winds the threshold up and the
	// crests flash white for seconds (the overshoot), so the reading is divided by that fill first (a lag
	// compensated reading; the threshold still settles from wherever the feedforward was wrong).
	constexpr float FIT_SLOPE = 0.0059f;
	if (whitecap_fit_wind < 0.0f) {
		whitecap_threshold = CLAMP(0.694f + FIT_SLOPE * wind_speed, -1.0f, 1.5f);
		whitecap_fit_wind = wind_speed;
		whitecap_fill_start = water_time;
		_push_foam_settings();
	} else if (Math::abs(wind_speed - whitecap_fit_wind) > 0.25f) {
		whitecap_threshold = CLAMP(whitecap_threshold + FIT_SLOPE * (wind_speed - whitecap_fit_wind), -1.0f, 1.5f);
		if (Math::abs(wind_speed - whitecap_fit_wind) > 3.0f) {
			whitecap_fill_start = water_time;
		}
		whitecap_fit_wind = wind_speed;
		_push_foam_settings();
	}
	const double dt = whitecap_clock < 0.0 ? 0.0 : water_time - whitecap_clock;
	whitecap_clock = water_time;
	if (dt <= 0.0 || dt > 0.5) {
		return;
	}
	const float fill = 1.0f - Math::exp(-(float)(water_time - whitecap_fill_start) / MAX(foam_persistence, 0.05f));
	if (fill < 0.15f) {
		return; // too early to read
	}
	constexpr float FLOOR = 1e-4f; // below this both read as clear sea
	constexpr float GAIN = 0.08f; // threshold change per second per e-fold of error
	const float err = CLAMP(Math::log((whitecap_measured / fill + FLOOR) / (get_whitecap_target_cover() + FLOOR)), -3.0f, 3.0f);
	whitecap_threshold = CLAMP(whitecap_threshold - GAIN * err * (float)dt, -1.0f, 1.5f);
	if (Math::abs(whitecap_threshold - whitecap_pushed) > 0.002f) {
		_push_foam_settings();
	}
}

void PhysXWaterSurface3D::set_foam_persistence(float p_seconds) {
	foam_persistence = MAX(p_seconds, 0.05f);
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
}

// Per-pixel normals read the solver's wave textures. The editor has no solver (still water there), and those
// textures' defaults drew the whole surface black: the still sheet's own normal is the exact one.
bool PhysXWaterSurface3D::_per_pixel_normals_shown() const {
	return normal_mode == NORMAL_MODE_PER_PIXEL && !Engine::get_singleton()->is_editor_hint();
}

void PhysXWaterSurface3D::set_normal_mode(NormalMode p_mode) {
	normal_mode = p_mode;
	if (water_material.is_valid()) {
		_set_shader_feature(SHADER_FEATURE_VERTEX_NORMALS, !_per_pixel_normals_shown());
		water_material->set_shader_parameter("per_pixel_normals", _per_pixel_normals_shown());
	}
}

void PhysXWaterSurface3D::set_wave_spreading(WaveSpreading p_spreading) {
	wave_spreading = p_spreading;
	_set_spreading();
}

void PhysXWaterSurface3D::set_swell(float p_swell) {
	swell = CLAMP(p_swell, 0.0f, 1.0f);
	_set_spreading();
}

// One swell for the open sea's waves and the surf: the shore trains are baked from it as well.
void PhysXWaterSurface3D::set_swell_height(float p_height) {
	swell_height = MAX(p_height, 0.0f);
	_apply_remote_swell();
	_update_cull_box();
	if (shore_baked_height >= 0.0f) {
		_bake_shore_waves();
	}
}

void PhysXWaterSurface3D::set_swell_period(float p_period) {
	swell_period = CLAMP(p_period, 4.0f, 25.0f);
	_apply_remote_swell();
	if (shore_baked_height >= 0.0f) {
		_bake_shore_waves();
	}
}

void PhysXWaterSurface3D::set_swell_direction(Vector2 p_direction) {
	swell_direction = p_direction;
	_apply_remote_swell();
	if (shore_baked_height >= 0.0f && shore_wave_direction.length_squared() < 1e-8f) {
		_bake_shore_waves();
	}
}

// Open sea only: a lake or pool (a surface_mesh outline) has no swell from outside.
Vector4 PhysXWaterSurface3D::_remote_swell() const {
	if (surface_mesh.is_valid() || swell_height <= 0.0f) {
		return Vector4();
	}
	const Vector2 d = swell_direction.length_squared() > 1e-8f ? swell_direction.normalized() : Vector2(0.8f, 0.6f);
	return Vector4(swell_height, swell_period, d.x, d.y);
}

void PhysXWaterSurface3D::_apply_remote_swell() {
	if (solver.is_available() && !Engine::get_singleton()->is_editor_hint()) {
		const Vector4 s = _remote_swell();
		solver.set_remote_swell(s);
		for (WaveCascade *c : extra_cascades) {
			c->solver.set_remote_swell(s);
		}
		if (detail_cascade != nullptr) {
			detail_cascade->solver.set_remote_swell(s);
		}
		return;
	}
	_rebuild();
}

void PhysXWaterSurface3D::_set_spreading() {
	if (solver.is_available() && !Engine::get_singleton()->is_editor_hint()) {
		solver.set_spreading(int(wave_spreading), swell);
		for (WaveCascade *c : extra_cascades) {
			c->solver.set_spreading(int(wave_spreading), swell);
		}
		if (detail_cascade != nullptr) {
			detail_cascade->solver.set_spreading(int(wave_spreading), swell);
		}
		return;
	}
	_rebuild();
}

void PhysXWaterSurface3D::set_fetch(float p_fetch) {
	fetch = MAX(p_fetch, 0.0f);
	_reinit_spectrum();
}

// A fetch-limited sea's waves are short: on a lake of a few hundred metres at 4 m/s the JONSWAP peak
// (omega_p = 22 (g^2 / (U F))^(1/3)) is about half a metre long, shorter than two cells of a 64 or 128 point
// grid over the 40 m tile, so the FFT held only the spectrum's tail below the peak and the lake lay flat
// (Hs 0.00 m against 0.03 m from the spectrum). The grid is raised until the peak spans at least four
// cells, up to 256 points (one cascade's tile keeps its size, so nothing else changes). Open sea, whose
// peak is metres long, keeps ocean_grid_resolution.
int PhysXWaterSurface3D::_resolved_ocean_grid_resolution() const {
	int n = ocean_grid_resolution;
	const float u = MAX(wind_speed, 0.5f);
	const float f = MAX(get_effective_fetch(), 1.0f);
	const float g = 9.81f;
	const float wp = 22.0f * Math::pow(g * g / (u * f), 1.0f / 3.0f);
	const float lambda_p = Math::TAU * g / (wp * wp);
	const float tile = MAX(ocean_domain_size.x, ocean_domain_size.y);
	while (n < 256 && tile / n > 0.25f * lambda_p) {
		n *= 2;
	}
	return n;
}

float PhysXWaterSurface3D::get_effective_fetch() const {
	if (fetch > 0.0f) {
		return fetch;
	}
	// Enclosed water (a surface_mesh outline) can't have more fetch than its
	// own size; an open square stands for a patch of open sea.
	return footprint_extent > 0.0 ? (float)footprint_extent : 100000.0f;
}

void PhysXWaterSurface3D::set_seabed_from_floor(bool p_enabled) {
	seabed_from_floor = p_enabled;
	_rebuild();
}

void PhysXWaterSurface3D::set_seabed_collision_mask(uint32_t p_mask) {
	seabed_collision_mask = p_mask;
	_rebuild();
}

void PhysXWaterSurface3D::set_seabed_probe_height(real_t p_height) {
	seabed_probe_height = MAX(p_height, real_t(0.01));
	_rebuild();
}

void PhysXWaterSurface3D::set_shallow_fade_depth(float p_depth) {
	shallow_fade_depth = MAX(p_depth, 0.01f);
	_rebuild();
}

void PhysXWaterSurface3D::set_mesh_detail(int p_detail) {
	mesh_detail = CLAMP(p_detail, 1, 4);
	_rebuild();
}

void PhysXWaterSurface3D::set_near_mesh_step(float p_step) {
	near_mesh_step = p_step <= 0.0f ? 0.0f : CLAMP(p_step, 0.005f, 1.0f);
	_rebuild();
}

void PhysXWaterSurface3D::set_render_extent(float p_extent) {
	render_extent = MAX(p_extent, 0.0f);
	_rebuild();
}

void PhysXWaterSurface3D::set_surface_mesh(const Ref<Mesh> &p_mesh) {
	surface_mesh = p_mesh;
	_rebuild();
}

void PhysXWaterSurface3D::set_water_type(int p_type) {
	water_type = CLAMP(p_type, 0, WaterTypes::TYPE_MAX - 1);
	WaterTypes::apply(water_material, water_type);
}

float PhysXWaterSurface3D::get_water_sighting_range() const {
	// The black-disc sighting range of the type (m), 0 for Custom: how far a diver or a fish can see.
	return WaterTypes::get(water_type).sighting_m;
}

void PhysXWaterSurface3D::set_water_material(const Ref<ShaderMaterial> &p_material) {
	water_material = p_material;
	WaterTypes::apply(water_material, water_type);
	shore_wave_activity_sent = -1.0f;
	if (mesh_instance != nullptr && water_material.is_valid()) {
		mesh_instance->set_material_override(water_material);
	}
}

void PhysXWaterSurface3D::set_underwater_enabled(bool p_enabled) {
	underwater_enabled = p_enabled;
	if (!underwater_enabled) {
		_set_underwater_shown(false);
	}
}

void PhysXWaterSurface3D::set_underwater_meniscus(float p_strength) {
	underwater_meniscus = CLAMP(p_strength, 0.0f, 1.0f);
}

void PhysXWaterSurface3D::set_underwater_caustic_shafts(bool p_enabled) {
	underwater_caustic_shafts = p_enabled;
}

// The same source as the surface, built twice more (see WATER_SHADER_SRC's head).
static constexpr const char *UNDERWATER_FOG_DEFINES = "#define UNDERWATER_FOG\n";
static constexpr const char *UNDERWATER_SURFACE_DEFINES = "#define UNDERWATER_SURFACE\n";

void PhysXWaterSurface3D::_make_underwater_materials(const Ref<Shader> &p_fog, const Ref<Shader> &p_surface) {
	underwater_fog_material.instantiate();
	underwater_fog_material->set_shader(p_fog);
	// Before the surface's underside among the transparent draws, which then covers it.
	underwater_fog_material->set_render_priority(-1);
	underwater_surface_material.instantiate();
	underwater_surface_material->set_shader(p_surface);
	_copy_underwater_params();
}

void PhysXWaterSurface3D::_copy_underwater_params() {
	List<PropertyInfo> uniforms;
	underwater_fog_material->get_shader()->get_shader_uniform_list(&uniforms);
	underwater_shared_params.clear();
	for (const PropertyInfo &pi : uniforms) {
		if (!pi.name.begins_with("underwater_")) {
			underwater_shared_params.push_back(pi.name);
		}
	}
	for (Ref<ShaderMaterial> m : { underwater_fog_material, underwater_surface_material }) {
		for (const StringName &name : underwater_shared_params) {
			const Variant v = water_material->get_shader_parameter(name);
			if (v.get_type() != Variant::NIL) {
				m->set_shader_parameter(name, v);
			}
		}
	}
}

// Whether the underwater passes can be drawn without waiting for a compile; starts the compiles when not.
bool PhysXWaterSurface3D::_underwater_ready() {
	if (underwater_quad.is_null()) {
		Ref<QuadMesh> quad;
		quad.instantiate();
		// 2 mm across: the vertex shader stretches it over the screen (POSITION); the path tracer sees a speck.
		quad->set_size(Vector2(0.002, 0.002));
		underwater_quad = quad;
	}
	if (underwater_fog_material.is_valid() || !ShaderReplacement::is_wanted()) {
		return true;
	}
	if (underwater_first_use.replacement.is_null() && !_first_use_waits()) {
		_first_use_start(underwater_first_use);
		// Neither is traced: the path tracer has the real surface, and the fog is drawn over its frame.
		_first_use_add(underwater_first_use, UNDERWATER_FOG_DEFINES, underwater_quad, false);
		_first_use_add(underwater_first_use, UNDERWATER_SURFACE_DEFINES, water_mesh, false);
		underwater_first_use.replacement->start(callable_mp(this, &PhysXWaterSurface3D::_underwater_prepared));
	}
	return false;
}

void PhysXWaterSurface3D::_underwater_prepared() {
	const Ref<Shader> fog = water_shared_shader_add(underwater_first_use.replacement->get_shader(0));
	const Ref<Shader> surface = water_shared_shader_add(underwater_first_use.replacement->get_shader(1));
	underwater_first_use.replacement.unref();
	// Made from another source than the water draws with by now: asked for again next frame.
	if (underwater_fog_material.is_null() && _first_use_fits(underwater_first_use)) {
		_make_underwater_materials(fog, surface);
	}
}

void PhysXWaterSurface3D::_set_underwater_shown(bool p_shown) {
	if (p_shown == underwater_shown) {
		return;
	}
	underwater_shown = p_shown;
	if (p_shown && underwater_fog_material.is_null()) {
		_make_underwater_materials(water_shared_shader(UNDERWATER_FOG_DEFINES + _drawn_src()), water_shared_shader(UNDERWATER_SURFACE_DEFINES + _drawn_src()));
	}
	if (p_shown && !seen_underwater) {
		seen_underwater = true;
		_store_shader_features();
	}
	if (p_shown && underwater_fog_instance == nullptr) {
		underwater_fog_instance = memnew(MeshInstance3D);
		underwater_fog_instance->set_mesh(underwater_quad);
		underwater_fog_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
		underwater_fog_instance->set_extra_cull_margin(16384.0);
		underwater_fog_instance->set_material_override(underwater_fog_material);
		add_child(underwater_fog_instance, false, INTERNAL_MODE_BACK);
	}
	if (underwater_fog_instance != nullptr) {
		underwater_fog_instance->set_visible(p_shown);
	}
	if (water_material.is_valid()) {
		if (p_shown && water_material->get_next_pass().is_null()) {
			water_material->set_next_pass(underwater_surface_material);
		} else if (!p_shown && water_material->get_next_pass() == underwater_surface_material) {
			water_material->set_next_pass(Ref<Material>());
		}
		water_material->set_shader_parameter("underwater_active", p_shown);
	}
	if (!p_shown) {
		underwater_camera_below = false;
		if (water_material.is_valid()) {
			water_material->set_shader_parameter("underwater_camera_below", false);
		}
	}
}

// Shows the underwater passes while the camera is within reach of the water and feeds them the
// camera's side of the surface and the light entering the water.
void PhysXWaterSurface3D::set_raster_reflections(bool p_enabled) {
	raster_reflections = p_enabled;
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("raster_reflections", raster_reflections);
	}
}

void PhysXWaterSurface3D::_update_raster_reflections() {
	raster_reflection_state.update(this, water_material, raster_reflections);
}

void PhysXWaterSurface3D::_update_underwater() {
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (cam == nullptr || water_material.is_null() || !is_visible_in_tree()) {
		_set_underwater_shown(false);
		return;
	}
	// The light in the water (the sun refracted in, the sky from above) serves the clear surface seen from
	// above as well as the camera under water.
	_update_water_light(cam);
	if (!underwater_enabled) {
		_set_underwater_shown(false);
		return;
	}
	const Vector3 cp = cam->get_global_position();
	const float level = get_global_position().y + _level();
	// The waves reach a few amplitudes up; the near plane a little further.
	const float reach = MAX(wave_amplitude * 4.0f, 2.0f) + (float)cam->get_near() * 2.0f;
	// Compiled before the camera gets there: from the start where an earlier run went under, else once it comes close.
	const bool wet_here = is_wet(cp);
	bool ready = underwater_fog_material.is_valid();
	if (!ready && features_settling == 0 && water_mesh.is_valid()) {
		constexpr float CLOSE = 15.0f; // m: a few seconds' walk
		const Vector2 drawn = _open_beyond() ? Vector2(render_extent, render_extent) : active_domain_size;
		const Vector2 from_edge = (Vector2(cp.x, cp.z) - grid_center).abs() - drawn * 0.5f;
		const bool close = cp.y < level + reach + CLOSE && MAX(from_edge.x, from_edge.y) < CLOSE;
		if (seen_underwater || close || (wet_here && cp.y <= level + reach)) {
			ready = _underwater_ready();
		}
	}
	if (!ready || !wet_here || cp.y > level + reach) {
		_set_underwater_shown(false);
		return;
	}
	float h = _own_height(cp);
	if (Math::is_finite(h)) {
		// The reach holds the highest wave anywhere, 4 m at the least with wave_amplitude at 1; the water at the camera is
		// far under it most of the time. Anyone wading, on a pier or in a boat had the full-screen fog and the surface's
		// underside drawn, every pixel of which found it was over the water. The margin holds what these heights miss:
		// they are a few frames old (more in high waves), and a body's wake may break right at the lens.
		constexpr float MARGIN = 0.5f; // m
		if (cp.y > h + MARGIN + 0.25f * surface_top_waves + (float)cam->get_near() * 2.0f) {
			_set_underwater_shown(false);
			return;
		}
	} else {
		h = level;
	}
	_set_underwater_shown(true);
	underwater_camera_below = cp.y < h;
	for (Ref<ShaderMaterial> m : { underwater_fog_material, underwater_surface_material }) {
		for (const StringName &name : underwater_shared_params) {
			const Variant v = water_material->get_shader_parameter(name);
			if (v.get_type() != Variant::NIL) {
				m->set_shader_parameter(name, v);
			}
		}
	}
	for (Ref<ShaderMaterial> m : { water_material, underwater_fog_material, underwater_surface_material }) {
		m->set_shader_parameter("underwater_active", true);
		m->set_shader_parameter("underwater_camera_below", underwater_camera_below);
		m->set_shader_parameter("underwater_sun_direction", water_light_sun_dir);
		m->set_shader_parameter("underwater_sun_irradiance", water_light_sun_irradiance);
		m->set_shader_parameter("underwater_sky_radiance", water_light_sky);
		m->set_shader_parameter("underwater_meniscus", underwater_meniscus);
		m->set_shader_parameter("underwater_caustic_shafts", underwater_caustic_shafts);
	}
	if (--underwater_lamp_scan <= 0) {
		underwater_lamp_scan = 30; // about half a second
		_scan_underwater_lamps(cp, level);
	}
	_update_underwater_lamps();
}

// The omni and spot lights under the surface nearest the camera (at most four), from the scene tree.
void PhysXWaterSurface3D::_scan_underwater_lamps(const Vector3 &p_camera, float p_level) {
	underwater_lamps.clear();
	if (!is_inside_tree()) {
		return;
	}
	struct Found {
		ObjectID id;
		float dist;
		bool operator<(const Found &p_other) const { return dist < p_other.dist; }
	};
	LocalVector<Found> found;
	LocalVector<Node *> stack;
	stack.push_back(get_tree()->get_root());
	while (!stack.is_empty()) {
		Node *n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		for (int i = 0; i < n->get_child_count(); i++) {
			stack.push_back(n->get_child(i));
		}
		Light3D *light = Object::cast_to<Light3D>(n);
		if (light == nullptr || (Object::cast_to<OmniLight3D>(n) == nullptr && Object::cast_to<SpotLight3D>(n) == nullptr) || !light->is_visible_in_tree()) {
			continue;
		}
		const Vector3 p = light->get_global_position();
		const float range = light->get_param(Light3D::PARAM_RANGE);
		const float dist = p.distance_to(p_camera);
		if (dist > range + 150.0f || p.y >= p_level || !is_wet(p)) {
			continue;
		}
		found.push_back({ light->get_instance_id(), dist });
	}
	found.sort();
	for (uint32_t i = 0; i < MIN(found.size(), 4u); i++) {
		underwater_lamps.push_back(found[i].id);
	}
}

void PhysXWaterSurface3D::_update_underwater_lamps() {
	PackedVector4Array pos;
	PackedVector4Array dir;
	PackedVector4Array color;
	PackedFloat32Array rim;
	pos.resize(4);
	dir.resize(4);
	color.resize(4);
	rim.resize(4);
	int count = 0;
	for (const ObjectID &id : underwater_lamps) {
		Light3D *light = ObjectDB::get_instance<Light3D>(id);
		if (light == nullptr || !light->is_inside_tree() || !light->is_visible_in_tree() || count >= 4) {
			continue;
		}
		const Transform3D xf = light->get_global_transform();
		pos.set(count, Vector4(xf.origin.x, xf.origin.y, xf.origin.z, light->get_param(Light3D::PARAM_RANGE)));
		const Vector3 travel = -xf.basis.get_column(2).normalized();
		const bool spot = Object::cast_to<SpotLight3D>(light) != nullptr;
		const float cutoff = spot ? Math::cos(Math::deg_to_rad(light->get_param(Light3D::PARAM_SPOT_ANGLE))) : -2.0f;
		dir.set(count, Vector4(travel.x, travel.y, travel.z, cutoff));
		const Color c = light->get_color().srgb_to_linear() * light->get_param(Light3D::PARAM_ENERGY) * Math::PI;
		color.set(count, Vector4(c.r, c.g, c.b, light->get_param(Light3D::PARAM_ATTENUATION)));
		rim.set(count, spot ? light->get_param(Light3D::PARAM_SPOT_ATTENUATION) : 1.0f);
		count++;
	}
	for (Ref<ShaderMaterial> m : { underwater_fog_material, underwater_surface_material }) {
		if (m.is_null()) {
			continue;
		}
		m->set_shader_parameter("uw_lamp_count", count);
		m->set_shader_parameter("uw_lamp_pos", pos);
		m->set_shader_parameter("uw_lamp_dir", dir);
		m->set_shader_parameter("uw_lamp_color", color);
		m->set_shader_parameter("uw_lamp_rim", rim);
	}
}

void PhysXWaterSurface3D::_update_water_light(const Camera3D *cam) {
	DirectionalLight3D *sun = raster_reflection_state.find_sun(this);
	Vector3 sun_dir(0, -1, 0);
	Vector3 sun_irradiance;
	water_light_sun_travel = Vector3();
	if (sun != nullptr && sun->is_visible_in_tree()) {
		// Light travels along the light's -Z; refracted down into the water (Snell, IOR 1.333) and
		// thinned by the surface's Fresnel reflection. Raster lights are pi x energy in irradiance.
		const Vector3 travel = -sun->get_global_transform().basis.get_column(2).normalized();
		const float cos_i = -travel.y;
		if (cos_i > 0.0f) {
			water_light_sun_travel = travel;
			const float sin_i = Math::sqrt(MAX(1.0f - cos_i * cos_i, 0.0f));
			const float sin_t = sin_i / 1.333f;
			const float cos_t = Math::sqrt(MAX(1.0f - sin_t * sin_t, 0.0f));
			Vector2 hz(travel.x, travel.z);
			hz = hz.length() > 1e-6f ? hz.normalized() : Vector2();
			sun_dir = Vector3(hz.x * sin_t, -cos_t, hz.y * sin_t);
			const float rs = (cos_i - 1.333f * cos_t) / (cos_i + 1.333f * cos_t);
			const float rp = (1.333f * cos_i - cos_t) / (1.333f * cos_i + cos_t);
			const float transmit = 1.0f - 0.5f * (rs * rs + rp * rp);
			const Color c = sun->get_color().srgb_to_linear() * sun->get_param(Light3D::PARAM_ENERGY) * Math::PI * transmit;
			sun_irradiance = Vector3(c.r, c.g, c.b);
		}
	}

	// The sky's radiance from above: the ambient light a white floor facing up would get, from the
	// environment's irradiance (baked once per sky).
	Ref<Environment> env = cam != nullptr ? cam->get_environment() : Ref<Environment>();
	if (env.is_null() && get_world_3d().is_valid()) {
		env = get_world_3d()->get_environment();
	}
	Color sky;
	if (env.is_valid()) {
		const Color ambient = env->get_ambient_light_color().srgb_to_linear() * env->get_ambient_light_energy();
		const Environment::AmbientSource source = env->get_ambient_source();
		const bool from_sky = env->get_sky().is_valid() && (source == Environment::AMBIENT_SOURCE_SKY || (source == Environment::AMBIENT_SOURCE_BG && env->get_background() == Environment::BG_SKY));
		if (from_sky) {
			const RID sky_rid = env->get_sky()->get_rid();
			// Again every few seconds (a sky that changes with the time of day), and until the sky has
			// been drawn once (before that the bake comes back black).
			// Read back without stalling the GPU: the radiance lands a few frames later.
			if (underwater_sky_readback.is_null()) {
				underwater_sky_readback.instantiate();
			}
			if ((sky_rid != underwater_sky_baked || --underwater_sky_rebake <= 0) && !underwater_sky_readback->pending) {
				underwater_sky_baked = sky_rid;
				underwater_sky_readback->request(sky_rid, true, Size2i(32, 16));
			}
			Ref<Image> pano;
			if (underwater_sky_readback->take(pano)) {
				// A black readback (a sky not drawn yet: the editor makes a new preview sky when its environment
				// changes) keeps the last radiance, as the reflections keep their bake (water_raster_reflections.cpp),
				// but only for two readbacks: a sky still black on the third is a dark sky (night), whose radiance is
				// black. Kept, the day's sky lit the clear water's in-scatter at night, and the night's exposure
				// (x136,000) drew a lake's far edge, its longest path through the water, as a white line.
				Color radiance;
				if (pano.is_valid() && !pano->is_empty()) {
					Color sum;
					for (int x = 0; x < pano->get_width(); x++) {
						sum += pano->get_pixel(x, 0);
					}
					radiance = sum / (float)pano->get_width();
					radiance = Color(MAX(radiance.r, 0.0f), MAX(radiance.g, 0.0f), MAX(radiance.b, 0.0f)); // (a black sky bakes to tiny negatives)
				}
				const bool lit = radiance.get_luminance() > 0.0f;
				underwater_sky_black_reads = lit ? 0 : underwater_sky_black_reads + 1;
				const bool dark = underwater_sky_black_reads >= 3;
				underwater_sky_rebake = lit ? 240 : 10; // a black read is read again soon (as the reflections' bake)
				if (lit || dark) {
					underwater_sky_radiance = radiance;
					underwater_sky_read = true;
					WaterRasterReflections::set_shared_sky_radiance(underwater_sky_radiance);
				}
			}
			// A new node (a lake just dug, the sea rebuilt by a re-solve) has read nothing back yet: it takes the
			// last radiance any water node read, not black.
			if (!underwater_sky_read) {
				WaterRasterReflections::get_shared_sky_radiance(underwater_sky_radiance);
			}
			const float sc = env->get_ambient_light_sky_contribution();
			sky = underwater_sky_radiance * env->get_ambient_light_energy() * sc + ambient * (1.0f - sc);
		} else if (source != Environment::AMBIENT_SOURCE_DISABLED) {
			sky = ambient;
		}
	}

	water_light_sun_dir = sun_dir;
	water_light_sun_irradiance = sun_irradiance;
	water_light_sky = Vector3(sky.r, sky.g, sky.b);
	water_material->set_shader_parameter("underwater_sun_direction", sun_dir);
	water_material->set_shader_parameter("underwater_sun_irradiance", sun_irradiance);
	water_material->set_shader_parameter("underwater_sky_radiance", water_light_sky);
}

void PhysXWaterSurface3D::set_reflected_light_enabled(bool p_enabled) {
	reflected_light_enabled = p_enabled;
	if (!p_enabled) {
		reflected_light.clear();
	}
}

void PhysXWaterSurface3D::_update_reflected_light() {
	if (!reflected_light_enabled) {
		return;
	}
	if (!is_visible_in_tree()) {
		reflected_light.clear(); // another water may have the light meanwhile
		return;
	}
	WaterLightMap::Sea sea;
	sea.wind_speed = wind_speed;
	sea.wind_direction = wind_direction;
	sea.amplitude = wave_amplitude;
	sea.fetch = get_effective_fetch();
	sea.depth = depth;
	Vector3 travel(0, -1, 0);
	Color light(0, 0, 0);
	const DirectionalLight3D *sun = raster_reflection_state.find_sun(this);
	if (sun != nullptr && sun->is_visible_in_tree()) {
		travel = -sun->get_global_transform().basis.get_column(2).normalized();
		float energy = sun->get_param(Light3D::PARAM_ENERGY) * reflected_light_energy;
		if (GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units")) {
			energy *= sun->get_param(Light3D::PARAM_INTENSITY) / float(Math::PI); // lux
			light = sun->get_correlated_color().srgb_to_linear();
		} else {
			light = Color(1, 1, 1);
		}
		light = light * sun->get_color().srgb_to_linear() * energy;
	}
	const Vector2 size = _open_beyond() ? Vector2(render_extent, render_extent) : domain_size;
	const Ref<World3D> world = get_world_3d();
	reflected_light.update(sea, water_time, travel, light, get_global_position().y + _level(), Rect2(grid_center - size * 0.5f, size), Math::SQRT2 * _shore_wind_sea_height(), world.is_valid() ? world->get_scenario() : RID());
}

void PhysXWaterSurface3D::set_caustics_enabled(bool p_enabled) {
	caustics_enabled = p_enabled;
	_rebuild();
}

void PhysXWaterSurface3D::set_caustics_sun_direction(Vector3 p_direction) {
	caustics_sun_direction = p_direction;
}

void PhysXWaterSurface3D::set_caustics_reference_depth(float p_depth) {
	caustics_reference_depth = MAX(p_depth, 0.1f);
}

Ref<Texture2D> PhysXWaterSurface3D::get_caustics_texture() const {
	if (!caustics_enabled || !solver.is_available() || caustics_texture.is_null()) {
		return Ref<Texture2D>();
	}
	caustics_texture_shared = true; // others read it now, so it is drawn whether or not the water shows
	return caustics_texture;
}

void PhysXWaterSurface3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_WORLD: {
			add_to_group(SNAME("_water_bodies")); // for the nodes that look the waters up while the game runs
			_origin_y(); // before the contract can hand this node to a worker
			WorldContracts::register_water(this);
			_connect_terrain();
			// A run-time ground edit (a crater, a trench) under the square measures the seabed again, as a hole does.
			if (WorldGround *g = WorldContracts::ground()) {
				const Callable cb = callable_mp(this, &PhysXWaterSurface3D::_on_terrain_holes_changed);
				if (!g->is_connected(SNAME("ground_edited"), cb)) {
					g->connect(SNAME("ground_edited"), cb);
				}
			}
			_rebuild();
			set_physics_process_internal(true);
			set_process_internal(true);
		} break;
		case NOTIFICATION_EXIT_WORLD: {
			_breakers_stop_thread();
			breaker_job.pending = false;
			WorldContracts::unregister_water(this);
			_disconnect_terrain();
			if (WorldGround *g = WorldContracts::ground()) {
				const Callable cb = callable_mp(this, &PhysXWaterSurface3D::_on_terrain_holes_changed);
				if (g->is_connected(SNAME("ground_edited"), cb)) {
					g->disconnect(SNAME("ground_edited"), cb);
				}
			}
			set_physics_process_internal(false);
			set_process_internal(false);
			_set_underwater_shown(false);
			reflected_light.clear();
			// The solver's textures go with this node (or are rebuilt on the
			// way back in): let go of them first.
			_detach_textures();
			_clear_body_foam();
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			_breakers_join(); // (this tick rebuilds what the lips read)
			_origin_y();
			_follow_weather(get_physics_process_delta_time());
			_rain_inflow_update(get_physics_process_delta_time());
			_sediment_update(get_physics_process_delta_time());
			_update(get_physics_process_delta_time());
			if (Engine::get_singleton()->is_last_physics_step()) {
				// The lips are drawn geometry (and the spray's emission points, read by GPU particles at a rate): once a
				// drawn frame, not once a tick. A slow frame runs several ticks before it is drawn (up to
				// physics/common/max_physics_steps_per_frame), and only the last lips would be seen. On the last tick:
				// they stand on the sea of the clock it is drawn at, and no later tick waits for the thread they are on.
				_update_breakers();
			}
			_update_crest_spray();
			_update_impact_spray();
			_update_crest_sheets((float)get_physics_process_delta_time());
			_wet_ground();
			if (!Engine::get_singleton()->is_editor_hint()) {
				body_contacts.update(
						get_tree(), get_physics_process_delta_time(),
						[this](const Vector3 &p) { return _own_height(p); },
						[this](const Vector3 &p) { return live_flow ? _own_flow(p) : Vector3(); },
						[this](const Vector3 &p) { return _own_vertical_speed(p); },
						[this](int o, const Vector3 &p, float r, float s) { submit_sphere(o, p, r, s); },
						[this](int o) { clear_sphere(o); },
						[this](const Vector3 &p, float r, float s) { submit_impulse(p, r, s); },
						[this](int o, const Vector3 &p, float r, float rate) {
							if (rate <= 0.0f) {
								body_foam_sources.erase(o);
								return;
							}
							WaterWakeSolver::Source src;
							src.world_xz = Vector2(p.x, p.z);
							src.radius = MAX(r, 0.05f);
							src.depth = 0.0f;
							src.foam = rate;
							src.drift = false;
							body_foam_sources[o] = src;
						});
				_update_body_foam(get_physics_process_delta_time());
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_update_reflected_light();
			// The lips started on this frame's physics tick: drawn this frame, as when the tick built them.
			_breakers_join();
			_breakers_apply();
			if (!Engine::get_singleton()->is_editor_hint()) {
				if (step_mode == STEP_MODE_PER_FRAME) {
					_frame_update();
				}
				_update_mesh_offset();
				_update_underwater();
				_update_raster_reflections();
				_update_water_clips(get_process_delta_time());
				_update_settled(get_process_delta_time());
				// The first step settles the shader's features; shown by the fourth frame whatever happens.
				if (features_settling > 0 && --features_settling == 0) {
					_show_surface();
				}
			} else if (water_material.is_valid()) {
				// The editor's view, seen through the editor's own camera: still water with the game's material,
				// so it needs the light in the water and the light it mirrors (the sun, the baked sky and the
				// lamps). Without the reflection uniforms the surface mirrors nothing and draws black.
				const Camera3D *cam = WorldContracts::get_view_camera(this);
				_update_water_light(cam);
				raster_reflection_state.update(this, water_material, raster_reflections, cam);
			}
		} break;
	}
}

// The sea cut where another surface owns the water (docs/ideas/water.md, "Sea-cave water"): every node in the
// "water_clippers" group gives capsules as eight floats each: a.x, a.z, b.x, b.z (world space), the radius at a and
// at b (negative at a: cut flat there) and the other surface's weight at a and at b (the cross-fade). Up to 32 reach
// the shader, nearest the camera first.
void PhysXWaterSurface3D::_update_water_clips(double p_delta) {
	water_clip_poll -= p_delta;
	if (water_clip_poll > 0.0 || water_material.is_null() || !is_inside_tree()) {
		return;
	}
	water_clip_poll = 0.5;
	struct Clip {
		Vector4 seg;
		Vector4 radius;
		float dist = 0.0f;
	};
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp ? vp->get_camera_3d() : nullptr;
	const Vector2 eye = cam ? Vector2(cam->get_global_position().x, cam->get_global_position().z) : Vector2();
	const Vector<Node *> nodes = get_tree()->get_nodes_in_group(SNAME("water_clippers"));
	PackedFloat32Array all;
	for (Node *n : nodes) {
		if (n->has_method(SNAME("get_water_clip_capsules"))) {
			all.append_array(PackedFloat32Array(n->call(SNAME("get_water_clip_capsules"))));
		}
	}
	const int count = all.size() / 8;
	// Which 32 are the nearest changes as the camera moves, once there are more.
	if (all == water_clip_last && (count <= 32 || eye.distance_squared_to(water_clip_eye) < 1.0)) {
		return;
	}
	water_clip_last = all;
	water_clip_eye = eye;
	LocalVector<Clip> clips;
	for (int i = 0; i < count; i++) {
		const float *v = all.ptr() + i * 8;
		Clip c;
		c.seg = Vector4(v[0], v[1], v[2], v[3]);
		c.radius = Vector4(v[4], v[5], CLAMP(v[6], 0.0f, 1.0f), CLAMP(v[7], 0.0f, 1.0f));
		c.dist = eye.distance_to(Geometry2D::get_closest_point_to_segment(eye, Vector2(v[0], v[1]), Vector2(v[2], v[3])));
		clips.push_back(c);
	}
	struct ClipNearer {
		bool operator()(const Clip &p_a, const Clip &p_b) const { return p_a.dist < p_b.dist; }
	};
	clips.sort_custom<ClipNearer>();
	const int shown = MIN(int(clips.size()), 32);
	Ref<Image> img = Image::create_empty(32, 2, false, Image::FORMAT_RGBAF);
	Rect2 bounds;
	for (int i = 0; i < shown; i++) {
		const Vector4 &a = clips[i].seg;
		const Vector4 &b = clips[i].radius;
		const Rect2 capsule = Rect2(Vector2(a.x, a.y), Size2()).expand(Vector2(a.z, a.w)).grow(MAX(Math::abs(b.x), Math::abs(b.y)) + 0.01f);
		bounds = i == 0 ? capsule : bounds.merge(capsule);
		img->set_pixel(i, 0, Color(a.x, a.y, a.z, a.w));
		img->set_pixel(i, 1, Color(b.x, b.y, b.z, b.w));
	}
	if (water_clip_texture.is_null()) {
		water_clip_texture = ImageTexture::create_from_image(img);
	} else {
		water_clip_texture->update(img);
	}
	water_material->set_shader_parameter(SNAME("water_clip_count"), shown);
	water_material->set_shader_parameter(SNAME("water_clip_bounds"), Vector4(bounds.position.x, bounds.position.y, bounds.get_end().x, bounds.get_end().y));
	water_material->set_shader_parameter(SNAME("water_clip_tex"), water_clip_texture);
}

void PhysXWaterSurface3D::_rebuild() {
	_breakers_join(); // (the lips' build reads it)
	if (!is_inside_world()) {
		return;
	}
	if (mesh_instance == nullptr) {
		mesh_instance = memnew(MeshInstance3D);
		// No raster shadow (the water's own pass lights what lies under it), but the path tracer's shadow rays from
		// under the water cross its surface, so the sun reaching the bed is absorbed on its way down (Beer-Lambert,
		// the leg the camera's ray alone left out) and filtered by the surface's Fresnel.
		mesh_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
		mesh_instance->set_shadow_renderers(RSE::SHADOW_RENDERER_PATH_TRACER);
		// Held back for the first update, which settles the shader's features (the contact map, the detail waves):
		// drawn before, the first variant compiled would be thrown away a frame later.
		if (!Engine::get_singleton()->is_editor_hint() && GLOBAL_GET_CACHED(bool, "physics/physx_3d/water/shader_feature_variants")) {
			mesh_instance->set_visible(false);
			features_settling = 4;
		}
		add_child(mesh_instance, false, INTERNAL_MODE_BACK);
	}
	if (water_material.is_null()) {
		_seed_shader_features();
		if (OS::get_singleton()->get_current_rendering_method() == "forward_plus") {
			// On for a sea over generated ground, with rocks and bodies in it, and off for a lake beside it: compiled into
			// both, they share one shader rather than build the same one twice.
			shader_features |= SHADER_FEATURE_SHORE_GROUND | SHADER_FEATURE_CONTACT_FOAM;
		}
		if (!_per_pixel_normals_shown()) {
			// From the first shader on: joining later it would wait for a second one, and until that is there the
			// editor's water would be black, reading wave textures only a running simulation makes.
			shader_features |= SHADER_FEATURE_VERTEX_NORMALS;
		}
		Ref<Shader> shader = water_shared_shader(_water_src());
		Ref<ShaderMaterial> m;
		m.instantiate();
		m->set_shader(shader);
		water_material = m;
		WaterTypes::apply(water_material, water_type);
		shore_wave_activity_sent = -1.0f;
	}
	// While its features settle the surface is undrawn and carries no material, so the renderer compiles no pipelines
	// for a variant a feature joining a frame later would drop (and wait for: see _seed_shader_features()).
	mesh_instance->set_material_override(features_settling > 0 || settled_first ? Ref<Material>() : Ref<Material>(water_material));

	// Shape: a surface_mesh footprint fits the ripple grid to its bounds and
	// masks everything outside it dry; without one, the plain square domain.
	Vector2 local_center;
	active_domain_size = domain_size;
	footprint_mask.clear();
	cell_depth.clear();
	cell_depth_mean.clear();
	shore_ground.clear();
	if (water_material.is_valid()) {
		water_material->set_shader_parameter(SNAME("shore_ground_on"), false);
	}
	footprint_extent = 0.0;
	water_mesh.unref();
	if (surface_mesh.is_valid()) {
		const Vector<Vector2> tris = _collect_footprint();
		if (tris.is_empty()) {
			WARN_PRINT("PhysXWaterSurface3D: surface_mesh has no triangles with any X/Z extent; using the square domain instead.");
		} else {
			Rect2 bounds(tris[0], Vector2());
			for (const Vector2 &v : tris) {
				bounds.expand_to(v);
			}
			local_center = bounds.get_center();
			// One dry cell of margin on each side, so the shoreline never sits
			// on the grid edge.
			const real_t side = MAX(bounds.size.x, bounds.size.y);
			footprint_extent = side;
			const real_t padded = side * (real_t)grid_resolution / (real_t)MAX(grid_resolution - 2, 1);
			active_domain_size = Vector2(padded, padded);
			footprint_mask = _rasterize_wet_mask(tris, local_center, active_domain_size, grid_resolution);
			water_mesh = _build_footprint_mesh(tris, bounds, MAX(grid_resolution, ocean_grid_resolution) * mesh_detail);
		}
	}
	if (water_mesh.is_null() && render_extent > MAX(ocean_domain_size.x, ocean_domain_size.y)) {
		water_mesh = _build_extended_plane(ocean_domain_size, ocean_grid_resolution * mesh_detail, render_extent, near_mesh_step / (real_t)mesh_detail);
	}
	if (water_mesh.is_null()) {
		Ref<PlaneMesh> plane;
		plane.instantiate();
		plane->set_size(ocean_domain_size);
		// Subdivisions, not vertex count -- PlaneMesh's own convention.
		plane->set_subdivide_width(ocean_grid_resolution * mesh_detail);
		plane->set_subdivide_depth(ocean_grid_resolution * mesh_detail);
		water_mesh = plane;
	}
	mesh_instance->set_mesh(water_mesh);
	mesh_offset = Vector2(Math::INF, Math::INF); // re-applied for the new mesh on the next update
	_update_cull_box();

	const Vector3 origin = get_global_position();
	grid_center = Vector2(origin.x, origin.z) + local_center;
	_build_shore_reach();

	water_material->set_shader_parameter("ripple_domain_size", active_domain_size);
	water_material->set_shader_parameter("ocean_domain_size", ocean_domain_size);
	_update_foam_streaks();
	water_material->set_shader_parameter("grid_center", grid_center);
	water_material->set_shader_parameter("open_sea_beyond", open_sea_beyond);
	water_material->set_shader_parameter("water_level", _level());
	water_material->set_shader_parameter("choppiness", choppiness);
	_set_shader_feature(SHADER_FEATURE_VERTEX_NORMALS, !_per_pixel_normals_shown());
	water_material->set_shader_parameter("per_pixel_normals", _per_pixel_normals_shown());
	flow_cells.clear(); // solved again for the new square once its seabed is known (_configure_solver())
	cached_live_velocity.clear();
	_update_flow_material();

	// NOTIFICATION_INTERNAL_PHYSICS_PROCESS fires in the editor too, not just
	// Play -- same gotcha PhysXVehicle3D/PhysXDestructible3D already guard
	// against (see PhysXVehicle3D::_build()'s own comment on it). Without
	// this, just having the scene open dispatches real GPU compute work
	// every physics tick, which is exactly what a user reported seeing (the
	// water visibly animating while only hovering nodes in the editor,
	// followed by an editor crash likely from the render-thread dispatch
	// getting into an inconsistent state under the editor's non-realtime
	// update loop). No solver setup at all in the editor -- the node shows
	// a static flat mesh there instead, matching this class's own doc
	// comment ("only runs in an actual running game").
	if (Engine::get_singleton()->is_editor_hint()) {
		// Light the new material now: until the next process it has the shader's defaults (no sky, no sun) and
		// drew one black frame of sea each time the editor rebuilt the generated water.
		if (water_material.is_valid() && is_inside_tree()) {
			const Camera3D *cam = WorldContracts::get_view_camera(this);
			_update_water_light(cam);
			raster_reflection_state.update(this, water_material, raster_reflections, cam);
		}
		return;
	}

	if (seabed_from_floor) {
		// Rays need the floor already in the physics space -- defer to the
		// first physics tick (see _update()).
		seabed_pending = true;
		return;
	}
	if (!footprint_mask.is_empty()) {
		const int cells = grid_resolution * grid_resolution;
		cell_depth.resize(cells);
		float *dw = cell_depth.ptrw();
		for (int i = 0; i < cells; i++) {
			dw[i] = footprint_mask[i] ? depth : WaterSolver::WALL_DEPTH;
		}
		_tide_capture_mean();
	}
	_configure_solver();
}

int PhysXWaterSurface3D::_sample_seabed(bool p_quiet) {
	_breakers_join(); // (the lips' build reads it)
	// One ray per ripple cell center, straight down from well above the water
	// onto static bodies only: anything else it hits (a floater, a player) is
	// excluded and the ray cast again. The seabed can rise above the water --
	// that's dry beach, depth <= 0.
	const real_t PROBE_ABOVE = seabed_probe_height;
	constexpr real_t PROBE_BELOW = 1000.0;
	constexpr int MAX_SKIPS = 8;
	const int n = grid_resolution;
	cell_depth.resize(n * n);
	float *dw = cell_depth.ptrw();
	const real_t surface_y = get_global_position().y + water_level;
	const Vector2 cell = active_domain_size / (real_t)n;
	const Vector2 grid_min = grid_center - active_domain_size * 0.5f;
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	// Terrain holes (cave mouths) leave the heightfield's collision open: a ray through one finds nothing.
	Node *terrain = terrain_source.is_empty() ? nullptr : get_node_or_null(terrain_source);
	// Rays meet only the collision that is loaded (a streamed terrain has it near its camera), and start below a hill
	// higher than the probe: past those, the terrain's own height, so a world's sea sees its whole coast (it read
	// all the land outside the loaded square as open water of the constant depth, so no wave ever shoaled or broke).
	const bool terrain_height = terrain != nullptr && terrain->has_method(SNAME("get_height"));
	int hits = 0;
	for (int z = 0; z < n; z++) {
		for (int x = 0; x < n; x++) {
			const int i = z * n + x;
			if (!footprint_mask.is_empty() && !footprint_mask[i]) {
				dw[i] = WaterSolver::WALL_DEPTH;
				continue;
			}
			const Vector2 p = grid_min + Vector2(x + 0.5f, z + 0.5f) * cell;
			PhysicsDirectSpaceState3D::RayParameters ray;
			ray.from = Vector3(p.x, surface_y + PROBE_ABOVE, p.y);
			ray.to = Vector3(p.x, surface_y - PROBE_BELOW, p.y);
			ray.collision_mask = seabed_collision_mask;
			ray.collide_with_areas = false;
			float d = depth; // nothing below: open water of the constant depth
			bool hit = false;
			for (int skip = 0; skip < MAX_SKIPS; skip++) {
				PhysicsDirectSpaceState3D::RayResult result;
				if (space == nullptr || !space->intersect_ray(ray, result)) {
					break;
				}
				if (ps->body_get_mode(result.rid) == PhysicsServer3D::BODY_MODE_STATIC) {
					d = surface_y - result.position.y;
					hits++;
					hit = true;
					break;
				}
				ray.exclude.insert(result.rid);
			}
			if (!hit && terrain_height) {
				// Through a hole onto nothing (no cave floor under it yet), or no collision here: the terrain's own
				// height closes it.
				const Vector3 at(p.x, surface_y, p.y);
				const float g = terrain->call(SNAME("get_height"), at);
				if (Math::is_finite(g)) {
					d = surface_y - g;
					hits++;
				}
			}
			dw[i] = d;
		}
	}
	if (hits == 0 && !p_quiet) {
		WARN_PRINT("PhysXWaterSurface3D: seabed_from_floor found no static body under the water (check seabed_collision_mask); using the constant depth.");
	}
	if (hits > 0) {
		_bake_shore_ground();
	}
	_tide_capture_mean();
	return hits;
}

// The terrain's ground under the square on a fine grid (TerrainGenerator3D.sample_heights, the final ground with its
// detail), every 2 m or at most 2048 points a side. Only for a square sea or lake (a surface_mesh footprint keeps its
// own walls), and only where the terrain can sample itself in bulk.
void PhysXWaterSurface3D::_bake_shore_ground() {
	_breakers_join(); // (the lips' build reads it)
	shore_ground.clear();
	shore_ground_size = Vector2i();
	Node *terrain = terrain_source.is_empty() ? nullptr : get_node_or_null(terrain_source);
	const bool can = terrain != nullptr && terrain->has_method(SNAME("sample_heights")) && footprint_mask.is_empty();
	if (can) {
		const float side = MAX(active_domain_size.x, active_domain_size.y);
		const float spacing = MAX(2.0f, side / 2048.0f);
		const Vector2i size(MAX(int(Math::ceil(active_domain_size.x / spacing)) + 1, 2), MAX(int(Math::ceil(active_domain_size.y / spacing)) + 1, 2));
		const Vector2 origin = grid_center - active_domain_size * 0.5f;
		Ref<Image> img = terrain->call(SNAME("sample_heights"), origin, spacing, size);
		if (img.is_valid() && img->get_width() == size.x && img->get_height() == size.y && img->get_format() == Image::FORMAT_RF) {
			const float base_y = get_global_position().y;
			const int count = size.x * size.y;
			shore_ground.resize(count);
			float *gw = shore_ground.ptrw();
			const PackedByteArray data = img->get_data();
			const float *src = reinterpret_cast<const float *>(data.ptr());
			for (int i = 0; i < count; i++) {
				gw[i] = Math::is_finite(src[i]) ? src[i] - base_y : 1.0e5f; // NaN: past the generated ground
			}
			shore_ground_size = size;
			shore_ground_min = origin;
			shore_ground_spacing = spacing;
		}
	}
	if (water_material.is_null()) {
		return;
	}
	if (shore_ground.is_empty()) {
		water_material->set_shader_parameter(SNAME("shore_ground_on"), false);
		return;
	}
	PackedByteArray bytes;
	bytes.resize(shore_ground.size() * sizeof(float));
	memcpy(bytes.ptrw(), shore_ground.ptr(), bytes.size());
	Ref<Image> tex_img = Image::create_from_data(shore_ground_size.x, shore_ground_size.y, false, Image::FORMAT_RF, bytes);
	if (shore_ground_texture.is_valid() && shore_ground_texture->get_width() == shore_ground_size.x && shore_ground_texture->get_height() == shore_ground_size.y) {
		shore_ground_texture->update(tex_img);
	} else {
		shore_ground_texture = ImageTexture::create_from_image(tex_img);
	}
	// Texel centres on the sample points.
	const Vector2 rect_min = shore_ground_min - Vector2(0.5f, 0.5f) * shore_ground_spacing;
	const Vector2 rect_size = Vector2(shore_ground_size) * shore_ground_spacing;
	water_material->set_shader_parameter(SNAME("shore_ground_tex"), shore_ground_texture);
	water_material->set_shader_parameter(SNAME("shore_ground_rect"), Color(rect_min.x, rect_min.y, rect_size.x, rect_size.y));
	_set_shader_feature(SHADER_FEATURE_SHORE_GROUND, true);
	water_material->set_shader_parameter(SNAME("shore_ground_on"), true);
}

bool PhysXWaterSurface3D::_shore_ground_at(float p_world_x, float p_world_z, float &r_ground) const {
	if (shore_ground.is_empty() || shore_ground_spacing <= 0.0f) {
		return false;
	}
	const float gx = (p_world_x - shore_ground_min.x) / shore_ground_spacing;
	const float gz = (p_world_z - shore_ground_min.y) / shore_ground_spacing;
	if (gx < 0.0f || gz < 0.0f || gx > float(shore_ground_size.x - 1) || gz > float(shore_ground_size.y - 1)) {
		return false;
	}
	const int x0 = MIN(int(gx), shore_ground_size.x - 2);
	const int z0 = MIN(int(gz), shore_ground_size.y - 2);
	const float fx = gx - float(x0);
	const float fz = gz - float(z0);
	const float *g = shore_ground.ptr();
	const int w = shore_ground_size.x;
	const float a = g[z0 * w + x0];
	const float b = g[z0 * w + x0 + 1];
	const float c = g[(z0 + 1) * w + x0];
	const float d = g[(z0 + 1) * w + x0 + 1];
	if (MAX(MAX(a, b), MAX(c, d)) >= 1.0e4f) {
		return false;
	}
	r_ground = Math::lerp(Math::lerp(a, b, fx), Math::lerp(c, d, fx), fz);
	return true;
}

void PhysXWaterSurface3D::_update_cell_fade() {
	cell_fade.resize(cell_depth.size());
	float *fw = cell_fade.ptrw();
	for (int i = 0; i < cell_depth.size(); i++) {
		fw[i] = WaterSolver::shallow_fade(cell_depth[i], shallow_fade_depth);
	}
	_bake_shore_waves(); // their refraction and breaking read the same depths
	_push_still_depth();
}

// The Compatibility renderer has no solver to hold the still-water depth and the chop's fade: the material reads them from
// one texture made here (r and g; WATER_NO_SOLVER in the shader), the values WaterSolverGPU::_rt_depth_bytes() uploads.
void PhysXWaterSurface3D::_push_still_depth() {
	const int n = grid_resolution;
	if (water_material.is_null() || n <= 0 || OS::get_singleton()->get_current_rendering_method() != "gl_compatibility") {
		return;
	}
	const int cells = n * n;
	const bool per_cell = cell_depth.size() == cells;
	Vector<uint8_t> bytes;
	bytes.resize(cells * 2 * sizeof(float));
	float *w = (float *)bytes.ptrw();
	for (int i = 0; i < cells; i++) {
		const float d = per_cell ? cell_depth[i] : depth;
		w[i * 2 + 0] = d <= WaterSolver::WALL_DEPTH * 0.5f ? 100.0f : d;
		w[i * 2 + 1] = WaterSolver::shallow_fade(d, shallow_fade_depth);
	}
	Ref<Image> image = Image::create_from_data(n, n, false, Image::FORMAT_RGF, bytes);
	image->convert(Image::FORMAT_RGH); // OpenGL ES 3 filters half floats, not floats
	if (still_depth_texture.is_valid() && still_depth_texture->get_width() == n) {
		still_depth_texture->update(image);
	} else {
		still_depth_texture = ImageTexture::create_from_image(image);
	}
	water_material->set_shader_parameter("shore_depth_tex", still_depth_texture);
}

void PhysXWaterSurface3D::_configure_solver() {
	_update_cell_fade();
	WaterSolver::Settings s;
	s.grid_resolution = grid_resolution;
	s.domain_size = active_domain_size;
	s.grid_center = grid_center;
	s.cell_depth = cell_depth;
	s.shallow_fade_depth = shallow_fade_depth;
	s.depth = depth;
	s.damping = damping;
	s.ripple_amplitude = ripple_amplitude;
	s.gravity = 9.81f;
	s.water_level = _level();
	s.ocean_grid_resolution = _resolved_ocean_grid_resolution();
	s.ocean_domain_size = ocean_domain_size;
	s.wind_speed = wind_speed;
	s.wind_direction = wind_direction;
	s.wave_amplitude = wave_amplitude;
	s.fetch = get_effective_fetch();
	s.caustics_enabled = caustics_enabled;
	s.ocean_k_min = wave_cascades > 1 ? _cascade_split(0) : 0.0f;
	s.ocean_k_max = 0.0f;
	s.wave_spreading = int(wave_spreading);
	s.swell = swell;
	s.remote_swell = _remote_swell();
	// configure() frees the solver's textures and makes new ones: let go of
	// the old ones first (a runtime change -- wave_amplitude, say -- drew with
	// freed textures until the new ones were bound).
	_detach_textures();
	solver.configure(s);
	_configure_cascades(s);
	// New foam textures start empty: the whitecap steering reads their fill from now.
	whitecap_fill_start = water_time;
	solver.set_foam_settings(foam_enabled, choppiness, _live_foam_threshold(), foam_persistence, shore_foam_band, shore_undertow);
	solver.set_swash_settings(swash_run_up, swash_drain_speed, wet_sand_dry_time);
	solver.set_flow_foam(flow_foam, flow_foam_persistence, flow_foam_impact);
	solver.set_advected_ripples(live_advected_ripples, flow_period);
	if (!solver.has_device() && !warned_no_device) {
		warned_no_device = true;
		WARN_PRINT("PhysXWaterSurface3D: the water compute solver could not start (no RenderingDevice / compute support).");
	}

	previous_ripple_height.clear();
	previous_ocean = WaterOceanGrid();
	frames_since_refresh = REFRESH_EVERY_FRAMES; // force an immediate CPU cache refresh on the next _update()
	_bake_flow();
}

void PhysXWaterSurface3D::_detach_textures() {
	const Ref<Texture2DRD> textures[] = { ripple_height_tex, ocean_height_tex, ocean_fade_tex, shore_depth_tex, ocean_disp_tex, ocean_deriv_tex, ocean_foam_tex, shore_foam_tex, swash_tex, caustics_texture, live_flow_texture, live_offset_texture };
	for (const Ref<Texture2DRD> &texture : textures) {
		if (texture.is_valid()) {
			texture->set_texture_rd_rid(RID());
		}
	}
	if (detail_cascade != nullptr && detail_cascade->deriv_tex.is_valid()) {
		detail_cascade->deriv_tex->set_texture_rd_rid(RID());
		if (detail_cascade->height_tex.is_valid()) {
			detail_cascade->height_tex->set_texture_rd_rid(RID());
		}
		if (detail_cascade->disp_tex.is_valid()) {
			detail_cascade->disp_tex->set_texture_rd_rid(RID());
		}
	}
	for (WaveCascade *c : extra_cascades) {
		const Ref<Texture2DRD> textures_c[] = { c->height_tex, c->disp_tex, c->deriv_tex, c->foam_tex };
		for (const Ref<Texture2DRD> &texture : textures_c) {
			if (texture.is_valid()) {
				texture->set_texture_rd_rid(RID());
			}
		}
	}
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("wave_cascade_count", 1);
	}
	textures_bound = false; // rebound once the solver's (new) textures exist
	_update_flow_material(); // (the baked flow until then)
}

void PhysXWaterSurface3D::_update_mesh_offset() {
	// Open water past the simulated square: the mesh's vertices spread out
	// with distance from its dense core, and far out they're meters apart --
	// too coarse for the short waves, so what's drawn there missed what
	// sample_height() (and so a boat) sees by tenths of a meter. The core
	// follows the camera instead, smoothly, every frame: near the camera the
	// dense vertices sample the waves finely wherever they sit, and the
	// coarse surface past it reshapes gradually (~1 cm per 5 cm moved, 20-35
	// m out) instead of jumping. (Snapping popped: whole 40 m ocean tiles
	// re-meshed everything past the core at once -- 15 cm jumps -- and
	// core-spacing steps made a constant 6 cm shimmer.)
	if (mesh_instance == nullptr || water_material.is_null() || surface_mesh.is_valid() || render_extent <= MAX(ocean_domain_size.x, ocean_domain_size.y)) {
		return;
	}
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (cam == nullptr) {
		return;
	}
	const Vector3 cp = cam->get_global_position();
	const Vector2 rel = Vector2(cp.x, cp.z) - grid_center;
	const Vector2 offset = rel;
	if (offset == mesh_offset) {
		return;
	}
	mesh_offset = offset;
	water_material->set_shader_parameter("mesh_offset", mesh_offset);
	_update_cull_box();
}

// How far the material's waves reach from the still water (m), for culling. In a sea summed from many waves one crest in
// 270,000 stands over 1.25 significant heights H_s: exp(-8 (c / H_s)^2), Longuet-Higgins 1952. The wind sea and the swell
// each get that much.
float PhysXWaterSurface3D::_wave_room() const {
	const float crest = 1.25f * (4.0f * _wind_sea_sigma_full() + _remote_swell().x);
	// (surface_offset() lays the film of the swash on a beach up to 3.3 m over the still water.)
	return MAX(MAX(crest, MAX(wave_amplitude * 4.0f, 2.0f) * wave_cascades) + shore_crest, 3.3f) + cull_margin;
}

// The mesh is flat and the shader displaces it, so culling needs room for the waves (and whatever else a material adds),
// about the level the water stands at.
void PhysXWaterSurface3D::_update_cull_box() {
	if (mesh_instance == nullptr || water_mesh.is_null()) {
		return;
	}
	AABB box = water_mesh->get_aabb();
	if (mesh_offset.is_finite() && mesh_offset != Vector2()) {
		box.position += mesh_instance->get_global_transform().basis.xform_inv(Vector3(mesh_offset.x, 0, mesh_offset.y));
	}
	box.position += mesh_instance->get_global_transform().basis.xform_inv(Vector3(0, _level(), 0));
	mesh_instance->set_custom_aabb(box.grow(_wave_room()));
}

// The astronomical tide by harmonic prediction (Pugh 1987, "Tides, Surges and Mean Sea-Level", ch. 4; Schureman
// 1958, "Manual of Harmonic Analysis and Prediction of Tides"): each constituent f H cos(V + u - g), V its
// equilibrium argument at Greenwich from the mean sun's hour angle T = 180 deg + 15 deg/h UT and the mean
// longitudes of the moon (s), sun (h) and lunar perigee (p) (Meeus 1998, ch. 25 and 47), by its Doodson number:
// M2 255.555 V = 2T - 2s + 2h; S2 273.555 V = 2T; N2 245.655 V = 2T - 3s + 2h + p; K1 165.555 V = T + h - 90;
// O1 145.555 V = T - 2s + h + 90. The nodal factors over the moon's 18.61-year node cycle N (Pugh 1987, Table 4.3):
// M2 and N2 f = 1.000 - 0.037 cos N, u = -2.1 sin N; K1 f = 1.006 + 0.115 cos N, u = -8.9 sin N; O1 f = 1.009 +
// 0.187 cos N, u = 10.8 sin N; S2 none. Against NOAA's own prediction for Boston (hilo, December 2026, 28 turns)
// these five give the turns within 11 min rms and 8 cm rms (docs/bench/water_surface/tide_test.gd).
float PhysXWaterSurface3D::tide_height(double p_jd_ut, const float *p_amplitudes, const float *p_phases_deg) {
	const double t = (p_jd_ut - 2451545.0) / 36525.0; // Julian centuries from J2000
	const double s = 218.3164477 + 481267.88123421 * t; // moon's mean longitude (deg)
	const double h = 280.46646 + 36000.76983 * t; // sun's mean longitude
	const double p = 83.3532465 + 4069.0137287 * t; // lunar perigee's mean longitude
	const double n = 125.04452 - 1934.136261 * t; // longitude of the moon's ascending node
	const double ut_h = Math::fmod(p_jd_ut + 0.5, 1.0) * 24.0;
	const double tt = 180.0 + 15.0 * ut_h; // T, the mean sun's hour angle at Greenwich
	const double n_rad = Math::deg_to_rad(Math::fmod(n, 360.0));
	const double cn = Math::cos(n_rad);
	const double sn = Math::sin(n_rad);
	const double f_m2 = 1.0 - 0.037 * cn;
	const double u_m2 = -2.1 * sn;
	const double v[TIDE_CONSTITUENTS] = { 2.0 * tt - 2.0 * s + 2.0 * h, 2.0 * tt, 2.0 * tt - 3.0 * s + 2.0 * h + p, tt + h - 90.0, tt - 2.0 * s + h + 90.0 };
	const double f[TIDE_CONSTITUENTS] = { f_m2, 1.0, f_m2, 1.006 + 0.115 * cn, 1.009 + 0.187 * cn };
	const double u[TIDE_CONSTITUENTS] = { u_m2, 0.0, u_m2, -8.9 * sn, 10.8 * sn };
	double sum = 0.0;
	for (int i = 0; i < TIDE_CONSTITUENTS; i++) {
		sum += f[i] * p_amplitudes[i] * Math::cos(Math::deg_to_rad(Math::fmod(v[i] + u[i] - p_phases_deg[i], 360.0)));
	}
	return float(sum);
}

float PhysXWaterSurface3D::get_tide_at_julian_day(double p_jd_ut) const {
	return tide_height(p_jd_ut, tide_amplitudes, tide_phases);
}

void PhysXWaterSurface3D::set_tide_amplitude(int p_constituent, float p_m) {
	ERR_FAIL_INDEX(p_constituent, TIDE_CONSTITUENTS);
	tide_amplitudes[p_constituent] = MAX(p_m, 0.0f);
}

float PhysXWaterSurface3D::get_tide_amplitude(int p_constituent) const {
	ERR_FAIL_INDEX_V(p_constituent, TIDE_CONSTITUENTS, 0.0f);
	return tide_amplitudes[p_constituent];
}

void PhysXWaterSurface3D::set_tide_phase(int p_constituent, float p_deg) {
	ERR_FAIL_INDEX(p_constituent, TIDE_CONSTITUENTS);
	tide_phases[p_constituent] = p_deg;
}

float PhysXWaterSurface3D::get_tide_phase(int p_constituent) const {
	ERR_FAIL_INDEX_V(p_constituent, TIDE_CONSTITUENTS, 0.0f);
	return tide_phases[p_constituent];
}

void PhysXWaterSurface3D::set_tide_enabled(bool p_enabled) {
	tide_enabled = p_enabled;
	if (!tide_enabled && tide_applied != 0.0f) {
		_apply_tide(0.0f);
	}
}

// The depths just measured or set are the mean level's: the tide adds to them from here.
void PhysXWaterSurface3D::_tide_capture_mean() {
	cell_depth_mean = cell_depth;
	if (tide_applied != 0.0f) {
		tide_applied = 0.0f;
		solver.set_water_level(_level());
		if (water_material.is_valid()) {
			water_material->set_shader_parameter("water_level", _level());
		}
		_update_cull_box();
	}
}

// Each tick: the tide at the weather's clock. The surface follows it in steps of 2 cm (a semidiurnal tide of 1.4 m
// moves at most 0.2 mm/s, a step every two minutes or so at real time), each step one pass over the grid: the depths
// (so the waterline, swash, shore foam band and wet sand all follow), the shore waves' shoaling, and the level the
// solver and the drawn surface stand at. No rebuild.
void PhysXWaterSurface3D::_update_tide() {
	float target = 0.0f;
#ifdef MODULE_WEATHER_ENABLED
	if (tide_enabled) {
		const WeatherMap3D *weather = WeatherMap3D::get_active();
		Node *clock = weather != nullptr && weather->is_inside_tree() && !weather->get_sky_clock().is_empty() ? weather->get_node_or_null(weather->get_sky_clock()) : nullptr;
		if (clock != nullptr && clock->has_method(SNAME("get_julian_day"))) {
			target = get_tide_at_julian_day(double(clock->call(SNAME("get_julian_day"))));
		}
	}
#endif
	if (Math::abs(target - tide_applied) < 0.02f && !(target == 0.0f && tide_applied != 0.0f)) {
		return;
	}
	_apply_tide(target);
}

void PhysXWaterSurface3D::_apply_tide(float p_tide) {
	tide_applied = p_tide;
	const int cells = cell_depth.size();
	if (cells > 0 && cell_depth_mean.size() == cells) {
		const float *m = cell_depth_mean.ptr();
		float *dw = cell_depth.ptrw();
		for (int i = 0; i < cells; i++) {
			dw[i] = m[i] <= 0.5f * WaterSolver::WALL_DEPTH ? m[i] : m[i] + p_tide; // walls stay walls
		}
		_update_cell_fade();
		if (solver.is_available()) {
			solver.update_seabed(cell_depth);
		}
	}
	solver.set_water_level(_level());
	_update_cull_box();
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("water_level", _level());
	}
	// For what follows the live sea level in other materials (TerrainMaterial3D's soaked beach band).
	if (RenderingServer *rs = RenderingServer::get_singleton()) {
		rs->global_shader_parameter_set(SNAME("sea_tide"), p_tide);
	}
}

void PhysXWaterSurface3D::_update(double p_delta) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	water_time += p_delta;
	solver.set_flow_clock((float)Math::fmod(water_time, 3600.0)); // (the advected ripples restart on the material's phases)
	if (step_mode == STEP_MODE_PER_FRAME) {
		water_time_dirty = true; // the material gets it once, in _frame_update()
	} else if (water_material.is_valid()) {
		// Wrapped so float precision holds up in long sessions.
		water_material->set_shader_parameter("water_time", (float)Math::fmod(water_time, 3600.0));
	}
	if (seabed_pending) {
		// A floor added with the water (a cave chunk and its pools) can reach the physics space a few ticks
		// later: no hit at all waits up to 30 ticks before settling on the constant depth.
		if (_sample_seabed(seabed_tries < 30) == 0 && seabed_tries < 30) {
			seabed_tries++;
			return;
		}
		seabed_pending = false;
		seabed_tries = 0;
		seabed_remeasure_pending = false; // just measured
		_configure_solver();
		return;
	}
	const bool has_device = solver.has_device();
	if (has_device || OS::get_singleton()->get_current_rendering_method() == "gl_compatibility") {
		_update_contact_foam();
		_push_shore_wave_activity();
	}
	if (!has_device) {
		// No solver (Compatibility, or a run without a renderer): what the CPU makes still follows the floor and the tide.
		if (seabed_remeasure_pending) {
			seabed_remeasure_pending = false;
			if (seabed_from_floor) {
				_sample_seabed();
				_update_cell_fade();
				_bake_flow();
			}
		}
		_update_tide();
		return;
	}
	// (Waits for a solver still being built, whose depth textures don't exist yet.)
	if (seabed_remeasure_pending && solver.is_available()) {
		seabed_remeasure_pending = false;
		if (seabed_from_floor) {
			_sample_seabed();
			_update_cell_fade();
			solver.update_seabed(cell_depth);
			_bake_flow();
		}
	}
	_update_tide();
	if (shore_waves) {
		// The swash reads the shore waves on the render thread, at this clock.
		solver.set_shore_clock(water_time, grid_center);
	}
	if (step_mode == STEP_MODE_PER_FRAME) {
		// Bodies / impulses submitted up to this tick are snapshotted with it; the GPU work waits for the frame.
		solver.queue_tick(p_delta); // no-ops until solver.is_available(), like step()
		for (WaveCascade *c : extra_cascades) {
			c->solver.queue_tick(p_delta);
		}
		if (detail_cascade != nullptr) {
			detail_cascade->solver.queue_tick(p_delta);
		}
		// Readbacks land at the end of a frame: this tick's sample_height() sees them, as it does per tick.
		_refresh_cpu_cache();
		return;
	}
	solver.step(p_delta); // no-ops internally until solver.is_available() (see water_solver.cpp)
	for (WaveCascade *c : extra_cascades) {
		c->solver.step(p_delta);
	}
	if (detail_cascade != nullptr) {
		detail_cascade->solver.step(p_delta);
	}
	_after_step();
	if (features_settling > 0) {
		features_settling = 0; // the first step's features are in: drawn from now on
		_show_surface();
	}
}

void PhysXWaterSurface3D::_note_read() const {
	if (!WorldWaterGlance::is_active()) {
		read_outside.set();
	}
}

void PhysXWaterSurface3D::_frame_update() {
	if (water_time_dirty) {
		water_time_dirty = false;
		if (water_material.is_valid()) {
			water_material->set_shader_parameter("water_time", (float)Math::fmod(water_time, 3600.0));
		}
	}
	if (!solver.has_queued_ticks()) {
		if (caustics_enabled && solver.take_caustics_deferred()) {
			_render_caustics(); // the last step's caustics waited for a frame that draws 3D
		}
		return; // no physics tick since the last frame: nothing moved
	}
	const Ref<World3D> world = is_inside_tree() ? get_world_3d() : Ref<World3D>();
	const RID scenario = world.is_valid() ? world->get_scenario() : RID();
	const AABB box = scenario.is_valid() && solver.can_rest() && GLOBAL_GET_CACHED(bool, "physics/physx_3d/water/rest_when_unseen") ? _seen_box() : AABB();
	const bool was_resting = awake_reason == nullptr;
	awake_reason = box.has_volume() ? _why_awake() : "off";
	auto each_solver = [&](auto &&p_do) {
		p_do(solver);
		for (WaveCascade *c : extra_cascades) {
			p_do(c->solver);
		}
		if (detail_cascade != nullptr) {
			p_do(detail_cascade->solver);
		}
	};
	perf_feature_add(PERF_WATER_STEPS, 1);
	perf_feature_add(PERF_WATER_STEPS_RESTED, awake_reason == nullptr);
	if (awake_reason == nullptr) {
		const bool refresh = ++rest_frame >= WaterSolver::REST_REFRESH_STEPS;
		each_solver([&](WaterSolver &r_solver) { r_solver.flush_rest(refresh, scenario, box); });
		if (!refresh) {
			_render_caustics(); // asked for with the waves, for the same views
			return;
		}
		rest_frame = 0;
	} else {
		// Several bodies of water that fall asleep together still take their full steps in different frames.
		rest_frame = int(uint64_t(get_instance_id()) % WaterSolver::REST_REFRESH_STEPS);
		each_solver([&](WaterSolver &r_solver) { r_solver.flush_ticks(); });
	}
	each_solver([&](WaterSolver &r_solver) {
		if (&r_solver == &solver) {
			r_solver.watch(scenario, box); // this one tells for all of them
		} else if (was_resting) {
			r_solver.watch(scenario, AABB()); // what it asked for is done
		}
	});
	_after_step();
}

// Whether the breaking lips are so near that heights as old as a resting surface's would show: a crest rises about 1 m/s,
// and until the water is awake again its lips stand up to a rest's steps and a readback behind. Farther off that is
// less than a pixel.
bool PhysXWaterSurface3D::_lips_near_camera() const {
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (breaker_stat_points <= 0 || breaker_instance == nullptr || cam == nullptr) {
		return false;
	}
	const float height = MAX((float)vp->get_visible_rect().size.y, 1.0f);
	const float lag = float(WaterSolver::REST_REFRESH_STEPS + 3) * MIN((float)get_process_delta_time(), 0.1f);
	const float reach = cam->get_projection() == Camera3D::PROJECTION_ORTHOGONAL ? INFINITY : lag * height / (2.0f * Math::tan(Math::deg_to_rad((float)cam->get_fov()) * 0.5f));
	// Measured to the rings themselves when they were built, up to a rest's steps ago: since then the camera has come
	// nearer by no more than it has moved.
	return breaker_nearest - (float)cam->get_global_position().distance_to(breaker_nearest_from) < reach;
}

// What keeps the water from resting, or null.
const char *PhysXWaterSurface3D::_why_awake() {
	const double delta = get_process_delta_time();
	unseen_frames = solver.take_seen() ? 0 : MIN(unseen_frames + 1, REST_UNSEEN_FRAMES);
	// A body reads every tick. A single look (a map that scans the ground now and then) takes the heights as they are,
	// a few frames older than usual.
	unread_frames = MIN(unread_frames + 1, REST_UNREAD_FRAMES);
	last_read_frames = MIN(last_read_frames + 1, REST_UNREAD_FRAMES);
	if (read_outside.is_set()) {
		read_outside.clear();
		if (last_read_frames <= REST_STEADY_FRAMES) {
			unread_frames = 0;
		}
		last_read_frames = 0;
	}
	rest_hold = MAX(rest_hold - float(delta), 0.0f);
	if (solver.take_changed()) {
		rest_hold = MAX(rest_hold, 1.0f); // a new level or bed reaches the ripple grid
	}
	if (solver.take_stirred()) {
		// The live velocities fade by exp(-damping t) (water_ripple.glsl): until 95% of what a body stirred is gone.
		rest_hold = MAX(rest_hold, CLAMP(3.0f / MAX(solver.get_damping(), 0.01f), 1.0f, 60.0f));
	}
	if (!textures_bound || features_settling > 0) {
		return "starting";
	}
	if (caustics_texture_shared || flow_texture_shared) {
		return "textures shared";
	}
	if (unseen_frames < REST_UNSEEN_FRAMES) {
		return "seen";
	}
	if (unread_frames < REST_UNREAD_FRAMES) {
		return "read";
	}
	if (rest_hold > 0.0f) {
		return "stirred";
	}
	// Drawn or thrown from the heights read back, near the camera: they need this frame's. (Sheets and spray only are
	// near it.)
	if (_lips_near_camera() || !sheets.is_empty() || (impact_spray_node != nullptr && impact_spray_node->is_emitting())) {
		return "breaking";
	}
	return nullptr;
}

// Where a view has to see into to need the waves: the drawn surface as culled, and the water under it, for a camera
// down there and for the light on the bed.
AABB PhysXWaterSurface3D::_seen_box() const {
	if (mesh_instance == nullptr) {
		return AABB();
	}
	AABB box = mesh_instance->get_global_transform().xform(mesh_instance->get_custom_aabb());
	// Down to the bed and to where the caustics fade, and to the camera when it is under water deeper than both: the light
	// that reaches everything round it comes through these waves (the underwater shader's surface_height_world).
	float under = caustics_enabled ? MAX(8.0f * caustics_reference_depth, depth) : depth;
	const Viewport *vp = get_viewport();
	const Camera3D *cam = vp != nullptr ? vp->get_camera_3d() : nullptr;
	if (cam != nullptr) {
		under = MAX(under, float(box.position.y - cam->get_global_position().y) + 1.0f);
	}
	box.position.y -= under;
	box.size.y += under;
	return caustics_enabled ? box.merge(_caustics_seen_box()) : box;
}

// Where a view has to see into for the caustics map to show in it: over the water the map covers, down to where the
// pattern has faded (the material's 8 reference depths), and to the sides as far as the light and the view can shift
// between the surface and such a bed (tan 48.6 degrees = 1.13 each in still water; 1.5 each leaves room for the waves).
AABB PhysXWaterSurface3D::_caustics_seen_box() const {
	const float fade_depth = 8.0f * caustics_reference_depth;
	const float waves = _wave_room();
	Vector2 half = solver.get_caustics_tile_size() * (0.5f * WaterSolverGPU::CAUSTICS_TILE_MARGIN);
	if (!_open_beyond()) {
		half = half.min(domain_size * 0.5f); // the map is even light past the grid (water_caustics_map.glsl, depth_at())
	}
	half += Vector2(3.0f, 3.0f) * fade_depth + Vector2(waves, waves);
	const float level = get_global_position().y + _level();
	return AABB(Vector3(grid_center.x - half.x, level - fade_depth - waves, grid_center.y - half.y), Vector3(half.x * 2.0f, fade_depth + 2.0f * waves, half.y * 2.0f));
}

void PhysXWaterSurface3D::_render_caustics() {
	if (solver.is_available() && caustics_enabled) {
		// The scene's sun when there is one up (the light the water is drawn with), else caustics_sun_direction.
		const Vector3 sun_travel = water_light_sun_travel.is_zero_approx() ? caustics_sun_direction : water_light_sun_travel;
		const Vector3 origin(grid_center.x, get_global_position().y, grid_center.y);
		solver.set_caustics_foam_shade(foam_shade);
		const Ref<World3D> world = is_inside_tree() ? get_world_3d() : Ref<World3D>();
		solver.render_caustics(origin, sun_travel, caustics_reference_depth, 1.333f, _open_beyond(), world.is_valid() ? world->get_scenario() : RID(), caustics_texture_shared ? AABB() : _caustics_seen_box());
		if (water_material.is_valid() && caustics_texture.is_valid()) {
			water_material->set_shader_parameter("caustics_on", true);
			water_material->set_shader_parameter("caustics_tex", caustics_texture);
			// The map's heights are about the node's origin, the drawn surface's about water_level above it.
			water_material->set_shader_parameter("caustics_origin", origin + Vector3(0.0f, _level(), 0.0f));
			water_material->set_shader_parameter("caustics_right", solver.get_caustics_light_right());
			water_material->set_shader_parameter("caustics_up", solver.get_caustics_light_up());
			water_material->set_shader_parameter("caustics_half_extent", solver.get_caustics_half_extent());
			water_material->set_shader_parameter("caustics_ref_depth", caustics_reference_depth);
			const Vector2 tile = solver.get_caustics_tile_size();
			water_material->set_shader_parameter("caustics_grid_half", MIN(tile.x, tile.y) * 0.5f * WaterSolverGPU::CAUSTICS_TILE_MARGIN);
		}
	} else if (water_material.is_valid()) {
		water_material->set_shader_parameter("caustics_on", false);
	}
}

void PhysXWaterSurface3D::_after_step() {
	_steer_whitecaps();
	if (solver.is_available()) {
		bool cascades_ready = true;
		for (WaveCascade *c : extra_cascades) {
			cascades_ready = cascades_ready && c->solver.is_available();
		}
		if (!textures_bound && cascades_ready) {
			_bind_textures();
		}
	}
	solver.take_caustics_deferred(); // drawn now, with this step's water
	_render_caustics();
	frames_since_refresh++;
	if (frames_since_refresh >= REFRESH_EVERY_FRAMES) {
		frames_since_refresh = 0;
		_refresh_cpu_cache();
	}
}

void PhysXWaterSurface3D::_bind_textures() {
	// Zero-copy: wrap the solver's own RD texture RIDs directly. Set once --
	// Texture2DRD holds the RID by reference, so whatever the blit shaders
	// write each step (see water_solver.cpp's rt_step()) is what the
	// material samples automatically; no per-frame reassignment needed.
	if (ripple_height_tex.is_null()) {
		ripple_height_tex.instantiate();
	}
	if (ocean_height_tex.is_null()) {
		ocean_height_tex.instantiate();
	}
	if (ocean_fade_tex.is_null()) {
		ocean_fade_tex.instantiate();
	}
	if (ocean_disp_tex.is_null()) {
		ocean_disp_tex.instantiate();
	}
	ocean_disp_tex->set_texture_rd_rid(solver.get_ocean_displacement_texture_rd_rid());
	if (ocean_deriv_tex.is_null()) {
		ocean_deriv_tex.instantiate();
	}
	ocean_deriv_tex->set_texture_rd_rid(solver.get_ocean_derivative_texture_rd_rid());
	if (ocean_foam_tex.is_null()) {
		ocean_foam_tex.instantiate();
	}
	ocean_foam_tex->set_texture_rd_rid(solver.get_ocean_foam_texture_rd_rid());
	if (live_flow_texture.is_null()) {
		live_flow_texture.instantiate();
	}
	live_flow_texture->set_texture_rd_rid(solver.get_velocity_texture_rd_rid());
	if (live_offset_texture.is_null()) {
		live_offset_texture.instantiate();
	}
	live_offset_texture->set_texture_rd_rid(solver.get_flow_offset_texture_rd_rid());
	if (shore_foam_tex.is_null()) {
		shore_foam_tex.instantiate();
	}
	shore_foam_tex->set_texture_rd_rid(solver.get_shore_foam_texture_rd_rid());
	if (swash_tex.is_null()) {
		swash_tex.instantiate();
	}
	swash_tex->set_texture_rd_rid(solver.get_swash_texture_rd_rid());
	ripple_height_tex->set_texture_rd_rid(solver.get_ripple_height_texture_rd_rid());
	ocean_height_tex->set_texture_rd_rid(solver.get_ocean_height_texture_rd_rid());
	ocean_fade_tex->set_texture_rd_rid(solver.get_ocean_fade_texture_rd_rid());
	if (shore_depth_tex.is_null()) {
		shore_depth_tex.instantiate();
	}
	shore_depth_tex->set_texture_rd_rid(solver.get_shore_depth_texture_rd_rid());
	if (caustics_enabled) {
		if (caustics_texture.is_null()) {
			caustics_texture.instantiate();
		}
		caustics_texture->set_texture_rd_rid(solver.get_caustics_texture_rd_rid());
	}
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("ripple_height_tex", ripple_height_tex);
		water_material->set_shader_parameter("ocean_height_tex", ocean_height_tex);
		water_material->set_shader_parameter("ocean_fade_tex", ocean_fade_tex);
		water_material->set_shader_parameter("shore_depth_tex", shore_depth_tex);
		water_material->set_shader_parameter("ocean_disp_tex", ocean_disp_tex);
		water_material->set_shader_parameter("ocean_deriv_tex", ocean_deriv_tex);
		water_material->set_shader_parameter("ocean_foam_tex", ocean_foam_tex);
		water_material->set_shader_parameter("shore_foam_tex", shore_foam_tex);
		water_material->set_shader_parameter("swash_tex", swash_tex);
		_push_contact_foam();
	}
	for (int i = 0; i < (int)extra_cascades.size(); i++) {
		WaveCascade *c = extra_cascades[i];
		const Ref<Texture2DRD> *slots[4] = { &c->height_tex, &c->disp_tex, &c->deriv_tex, &c->foam_tex };
		const RID rids[4] = { c->solver.get_ocean_height_texture_rd_rid(), c->solver.get_ocean_displacement_texture_rd_rid(), c->solver.get_ocean_derivative_texture_rd_rid(), c->solver.get_ocean_foam_texture_rd_rid() };
		const char *names[4] = { "cascade_height_", "cascade_disp_", "cascade_deriv_", "cascade_foam_" };
		for (int k = 0; k < 4; k++) {
			Ref<Texture2DRD> &t = const_cast<Ref<Texture2DRD> &>(*slots[k]);
			if (t.is_null()) {
				t.instantiate();
			}
			t->set_texture_rd_rid(rids[k]);
			if (water_material.is_valid()) {
				water_material->set_shader_parameter(String(names[k]) + itos(i + 1), t);
			}
		}
		if (water_material.is_valid()) {
			water_material->set_shader_parameter("cascade_domain_" + itos(i + 1), c->domain);
		}
	}
	if (detail_cascade != nullptr) {
		if (detail_cascade->deriv_tex.is_null()) {
			detail_cascade->deriv_tex.instantiate();
		}
		detail_cascade->deriv_tex->set_texture_rd_rid(detail_cascade->solver.get_ocean_derivative_texture_rd_rid());
		if (detail_cascade->height_tex.is_null()) {
			detail_cascade->height_tex.instantiate();
		}
		detail_cascade->height_tex->set_texture_rd_rid(detail_cascade->solver.get_ocean_height_texture_rd_rid());
		if (detail_cascade->disp_tex.is_null()) {
			detail_cascade->disp_tex.instantiate();
		}
		detail_cascade->disp_tex->set_texture_rd_rid(detail_cascade->solver.get_ocean_displacement_texture_rd_rid());
		if (water_material.is_valid()) {
			water_material->set_shader_parameter("detail_deriv_tex", detail_cascade->deriv_tex);
			water_material->set_shader_parameter("detail_height_tex", detail_cascade->height_tex);
			water_material->set_shader_parameter("detail_disp_tex", detail_cascade->disp_tex);
		}
	}
	_update_detail_material();
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("wave_cascade_count", 1 + (int)extra_cascades.size());
		water_material->set_shader_parameter("tile_blend", wave_tile_breakup);
		water_material->set_shader_parameter("foam_crest_threshold", foam_enabled ? _live_foam_threshold() : -100.0f);
	}
	textures_bound = true;
	_update_flow_material(); // the live flow's texture exists now
	_update_shore_material();
}

// The highest the waves and ripples stand, for the shader's wave shadows: the sum of each layer's highest point in the
// CPU's copies, or five times the whole sea's rms height where that is less (the layers' crests hardly ever meet; one
// point in three million stands higher). The copies are a few frames old and a splash can grow in between, so a quarter
// and 5 cm are added.
void PhysXWaterSurface3D::_update_surface_top() {
	if (water_material.is_null()) {
		return;
	}
	// The grids change when a readback lands, at most once a drawn frame; a slow frame runs several ticks.
	if (surface_top_stale) {
		surface_top_stale = false;
		_measure_surface_top();
	}
	const float waves = surface_top_waves * (1.0f + wave_reflection); // A cliff throws part of the waves back.
	const float ripples = MAX(surface_top_ripples - _level(), 0.0f);
	float wakes_top = 0.0f;
	for (int i = 0; i < MAX_WAKES; i++) {
		const PhysXWaterWake3D *wake = ObjectDB::get_instance<PhysXWaterWake3D>(wakes[i]);
		wakes_top += wake != nullptr ? 1.25f * wake->get_highest() + 0.05f : 0.0f;
	}
	// In steps of 5 cm, rounded up, so a calm sea doesn't send a new value every frame.
	const auto send = [this](const StringName &p_name, float p_top) {
		const float top = Math::ceil(p_top * 20.0f) / 20.0f;
		if (float(water_material->get_shader_parameter(p_name)) != top) {
			water_material->set_shader_parameter(p_name, top);
		}
	};
	send(SNAME("surface_top"), surface_top_known ? _level() + waves + 1.25f * ripples + 0.05f : 1e6f);
	send(SNAME("wake_top"), wakes_top);
}

void PhysXWaterSurface3D::_measure_surface_top() {
	float crests = 0.0f;
	double variance = 0.0;
	const auto add = [&](const WaterOceanGrid &p_grid) {
		const int count = p_grid.cells();
		const float *r = p_grid.height();
		float top = 0.0f;
		double sum2 = 0.0;
		// In eight lanes, for the compiler to take four or eight at once: it may not reorder a plain sum.
		constexpr int LANES = 8;
		const int even = count - count % LANES;
		for (int row = 0; row < even; row += 512) {
			float tops[LANES] = {};
			float sums[LANES] = {};
			for (int i = row; i < MIN(row + 512, even); i += LANES) {
				for (int k = 0; k < LANES; k++) {
					const float h = r[(i + k) * WaterOceanGrid::STRIDE];
					tops[k] = h > tops[k] ? h : tops[k];
					sums[k] += h * h;
				}
			}
			for (int k = 0; k < LANES; k++) {
				top = MAX(top, tops[k]);
				sum2 += sums[k];
			}
		}
		for (int i = even; i < count; i++) {
			const float h = r[i * WaterOceanGrid::STRIDE];
			top = MAX(top, h);
			sum2 += h * h;
		}
		crests += top;
		variance += sum2 / MAX(count, 1);
	};
	surface_top_known = !cached_ripple_height.is_empty() && !cached_ocean.is_empty(); // Else no bound yet.
	add(cached_ocean);
	for (const WaveCascade *c : extra_cascades) {
		surface_top_known = surface_top_known && !c->grid.is_empty();
		add(c->grid);
	}
	surface_top_waves = MIN(1.25f * crests, 5.0f * Math::sqrt((float)variance));
	surface_top_ripples = -1e6f;
	const int cells = cached_ripple_height.size();
	const float *r = cached_ripple_height.ptr();
	for (int i = 0; i < cells; i++) {
		surface_top_ripples = MAX(surface_top_ripples, r[i]);
	}
}

void PhysXWaterSurface3D::_refresh_cpu_cache() {
	_breakers_join(); // (the lips' build reads it)
	// CPU-side cache for sample_height() only -- rendering doesn't touch
	// this at all (see _bind_textures()). Non-blocking: just whatever the
	// solver's last async readback landed, a few frames stale -- fine for
	// buoyancy, see water_solver.h's own note on why this stays a separate
	// path from the zero-copy texture above.
	Vector<float> ripple;
	double ripple_time = cached_ripple_time;
	solver.get_height_grid(ripple, cached_ripple_n, cached_ripple_domain, &ripple_time);
	if (ripple_time != cached_ripple_time) {
		previous_ripple_height = cached_ripple_height;
		previous_ripple_time = cached_ripple_time;
		cached_ripple_time = ripple_time;
		surface_top_stale = true;
	}
	surface_top_stale = surface_top_stale || ripple.size() != cached_ripple_height.size();
	cached_ripple_height = ripple;
	if (live_flow) {
		solver.get_velocity_grid(cached_live_velocity);
	}
	WaterOceanGrid ocean;
	double ocean_time = cached_ocean_time;
	solver.get_ocean_grid(ocean, cached_ocean_n, cached_ocean_domain, &ocean_time);
	if (ocean_time != cached_ocean_time) {
		previous_ocean = cached_ocean;
		previous_ocean_time = cached_ocean_time;
		cached_ocean_time = ocean_time;
		surface_top_stale = true;
	}
	surface_top_stale = surface_top_stale || ocean.cells() != cached_ocean.cells();
	cached_ocean = ocean;
	for (WaveCascade *c : extra_cascades) {
		WaterOceanGrid grid;
		double t = c->time;
		c->solver.get_ocean_grid(grid, c->n, c->cached_domain, &t);
		if (t != c->time) {
			c->previous = c->grid;
			c->previous_time = c->time;
			c->time = t;
			surface_top_stale = true;
		}
		surface_top_stale = surface_top_stale || grid.cells() != c->grid.cells();
		c->grid = grid;
	}
	_update_surface_top();
	// The chop's rms height as simulated (the two shortest cascades, as v_crest; separate bands, so their
	// variances add), for the crest glow. Measured, not taken from the spectrum's formula: the grids hold what the swell, spreading and the
	// resolved bands actually made. A few times a second is plenty for a sea that changes over minutes.
	if (--sigma_countdown <= 0 && !cached_ocean.is_empty()) {
		sigma_countdown = 32;
		double var = 0.0;
		auto add = [&var](const WaterOceanGrid &p_grid) {
			const int count = p_grid.cells();
			if (count == 0) {
				return;
			}
			const float *r = p_grid.height();
			double sum = 0.0, sum2 = 0.0;
			for (int i = 0; i < count; i++) {
				const float h = r[i * WaterOceanGrid::STRIDE];
				sum += h;
				sum2 += (double)h * h;
			}
			const double mean = sum / count;
			var += MAX(sum2 / count - mean * mean, 0.0);
		};
		add(cached_ocean);
		if (!extra_cascades.is_empty()) {
			add(extra_cascades[0]->grid);
		}
		const float sigma = Math::sqrt((float)var);
		if (sigma > 0.0f && water_material.is_valid() && Math::abs(sigma - measured_sigma) > 0.02f * MAX(measured_sigma, 0.01f)) {
			measured_sigma = sigma;
			print_verbose(vformat("Water: the chop's rms height is %.2f m (crest glow).", sigma));
			water_material->set_shader_parameter("crest_sigma", MAX(measured_sigma, 0.02f));
		}
	}
}

float PhysXWaterSurface3D::_bilinear_sample(const Vector<float> &p_grid, int p_n, Vector2 p_domain, float p_world_x, float p_world_z, bool p_repeat) const {
	if (p_grid.is_empty() || p_n <= 0) {
		return 0.0f;
	}
	DEV_ASSERT(p_grid.size() >= p_n * p_n);
	return _bilinear_read(p_grid.ptr(), _bilinear_cell(p_n, p_domain, p_world_x, p_world_z, p_repeat));
}

float PhysXWaterSurface3D::sample_height(Vector3 p_world_pos) const {
	return sample_height_excluding_wake(p_world_pos, ObjectID());
}

// The ripple layer's height at grid-relative (x, z). Past the simulated square the ripples ease back to still water, as
// the shader draws them.
float PhysXWaterSurface3D::_ripple_height_at(const Vector<float> &p_height, float p_x, float p_z) const {
	const float from_center = MAX(Math::abs(p_x / cached_ripple_domain.x), Math::abs(p_z / cached_ripple_domain.y));
	const float inside = 1.0f - Math::smoothstep(0.46f, 0.5f, from_center);
	return Math::lerp(_level(), _bilinear_sample(p_height, cached_ripple_n, cached_ripple_domain, p_x, p_z), inside);
}

float PhysXWaterSurface3D::_ocean_fade_at(float p_x, float p_z) const {
	const float fade = cell_fade.is_empty() ? 1.0f : _bilinear_sample(cell_fade, grid_resolution, active_domain_size, p_x, p_z);
	// Open sea past the square: full chop there, not the edge cell's (the shader's fade_r()).
	const float beyond = (open_sea_beyond && _open_beyond()) ? Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(p_x / active_domain_size.x), Math::abs(p_z / active_domain_size.y)))) : 0.0f;
	// Sheltered behind a stack or a cliff (the lee's factor, as the shader's).
	return Math::lerp(fade, 1.0f, beyond) * _obstacle_lee_at(p_x + grid_center.x, p_z + grid_center.y);
}

// With choppy displacement the surface point above (x, z) rested somewhere else: find p0 with p0 + s * D(p0) = (x, z) by
// fixed-point iteration (s matches the shader's -choppiness * fade), then read the ocean height there.
// (The ocean layer is anchored to the world, as the shader reads it: its samples are at world xz, so a re-centre of the
// ripple grid never slides the waves a boat rides.)
float PhysXWaterSurface3D::_ocean_height_at(bool p_previous, float p_x, float p_z, float p_fade) const {
	struct Layer {
		const WaterOceanGrid *grid;
		int n;
		Vector2 domain;
	};
	Layer layers[MAX_WAVE_CASCADES];
	int count = 0;
	if (p_previous) {
		layers[count++] = { &previous_ocean, cached_ocean_n, cached_ocean_domain };
	} else {
		layers[count++] = { &cached_ocean, cached_ocean_n, cached_ocean_domain };
	}
	for (const WaveCascade *c : extra_cascades) {
		if (count >= MAX_WAVE_CASCADES) {
			break;
		}
		// A cascade without a previous readback yet stands still (adds no speed).
		const bool prev = p_previous && c->previous.cells() == c->grid.cells();
		layers[count++] = prev ? Layer{ &c->previous, c->n, c->cached_domain } : Layer{ &c->grid, c->n, c->cached_domain };
	}
	Vector2 p0(p_x, p_z);
	const float s = -choppiness * p_fade;
	// Carried by the flow as the shader draws it (ocean_tex()); the phases change slowly over p0's few
	// centimetres of iteration, so they are taken at the point itself.
	Vector2 oa, ob;
	const float w = _flow_phases(p_x, p_z, oa, ob);
	if (s != 0.0f) {
		for (int it = 0; it < 4; it++) {
			Vector2 d;
			for (int l = 0; l < count; l++) {
				const Layer &L = layers[l];
				if (L.grid->has_displacement()) {
					d += _ocean_flow_sample2(L.grid->dx(), L.grid->dz(), p0.x, p0.y, w, oa, ob, L.n, L.domain);
				}
			}
			p0 = Vector2(p_x, p_z) - d * s;
		}
	}
	float h = 0.0f;
	for (int l = 0; l < count; l++) {
		const Layer &L = layers[l];
		if (!L.grid->is_empty()) {
			h += _ocean_flow_sample(L.grid->height(), p0.x, p0.y, w, oa, ob, L.n, L.domain);
		}
	}
	return h * p_fade;
}

float PhysXWaterSurface3D::sample_vertical_speed(Vector3 p_world_pos) const {
	if (is_wet(p_world_pos)) {
		_note_read();
	}
	return _own_vertical_speed(p_world_pos);
}

float PhysXWaterSurface3D::_own_vertical_speed(const Vector3 &p_world_pos) const {
	if (!is_wet(p_world_pos)) {
		return 0.0f;
	}
	const float x = p_world_pos.x - grid_center.x;
	const float z = p_world_pos.z - grid_center.y;
	float speed = 0.0f;
	const double ripple_dt = cached_ripple_time - previous_ripple_time;
	// A resting ripple layer has no new readbacks: its last two say nothing about now.
	if (!solver.is_ripple_resting() && ripple_dt > 0.0 && !cached_ripple_height.is_empty() && previous_ripple_height.size() == cached_ripple_height.size()) {
		speed += (_ripple_height_at(cached_ripple_height, x, z) - _ripple_height_at(previous_ripple_height, x, z)) / (float)ripple_dt;
	}
	{
		float rate = 0.0f;
		_shore_eta_at(x, z, &rate);
		speed += rate;
	}
	const double ocean_dt = cached_ocean_time - previous_ocean_time;
	if (ocean_dt > 0.0 && !cached_ocean.is_empty() && previous_ocean.cells() == cached_ocean.cells()) {
		const float fade = _ocean_fade_at(x, z);
		speed += (_ocean_height_at(false, x, z, fade) - _ocean_height_at(true, x, z, fade)) / (float)ocean_dt;
	}
	return speed;
}

int PhysXWaterSurface3D::register_wake(ObjectID p_wake) {
	for (int i = 0; i < MAX_WAKES; i++) {
		if (wakes[i] == p_wake || ObjectDB::get_instance(wakes[i]) == nullptr) {
			wakes[i] = p_wake;
			return i;
		}
	}
	return -1;
}

void PhysXWaterSurface3D::unregister_wake(int p_slot) {
	ERR_FAIL_INDEX(p_slot, MAX_WAKES);
	wakes[p_slot] = ObjectID();
	if (water_material.is_valid()) {
		water_material->set_shader_parameter("wake_height_" + itos(p_slot), Variant());
		water_material->set_shader_parameter("wake_rect_" + itos(p_slot), Vector4());
	}
}

void PhysXWaterSurface3D::set_wake_slot(int p_slot, const Ref<Texture2D> &p_height, const Vector4 &p_rect) {
	ERR_FAIL_INDEX(p_slot, MAX_WAKES);
	if (water_material.is_null()) {
		return;
	}
	const String i = itos(p_slot);
	if (water_material->get_shader_parameter("wake_height_" + i) != Variant(p_height)) {
		water_material->set_shader_parameter("wake_height_" + i, p_height);
	}
	water_material->set_shader_parameter("wake_rect_" + i, p_rect);
}

float PhysXWaterSurface3D::_sample_height_excluding_wake_bind(Vector3 p_world_pos, Object *p_wake) const {
	return sample_height_excluding_wake(p_world_pos, p_wake != nullptr ? p_wake->get_instance_id() : ObjectID());
}

float PhysXWaterSurface3D::sample_height_excluding_wake(Vector3 p_world_pos, ObjectID p_wake) const {
	const float h = _sample_height_at(p_world_pos, p_wake, _origin_y());
	if (Math::is_finite(h)) {
		_note_read();
	}
	return h;
}

float PhysXWaterSurface3D::_origin_y() const {
	if (Thread::is_main_thread() && is_inside_tree()) {
		origin_y_cache.store(float(get_global_position().y), std::memory_order_relaxed);
	}
	return origin_y_cache.load(std::memory_order_relaxed);
}

// sample_height_excluding_wake with the node's height given (safe off the main thread).
float PhysXWaterSurface3D::_sample_height_at(Vector3 p_world_pos, ObjectID p_wake, float p_origin_y) const {
	if (!is_wet(p_world_pos)) {
		return -Math::INF;
	}
	const float x = p_world_pos.x - grid_center.x;
	const float z = p_world_pos.z - grid_center.y;
	// The ripple readback already includes water_level (it's the composed
	// height the renderer draws), so only fall back to it before the first
	// readback lands. Both are relative to the node, like the rendered mesh.
	const float ripple = cached_ripple_height.is_empty() ? _level() : _ripple_height_at(cached_ripple_height, x, z);
	const float fade = _ocean_fade_at(x, z);
	float ocean = _ocean_height_at(false, x, z, fade);
	// The waves reflected off a steep face nearby: the incident sea read at the point's mirror image behind it.
	{
		Vector2 m;
		const float kr = _obstacle_reflect_at(p_world_pos.x, p_world_pos.z, m);
		if (kr > 0.0f) {
			const float mx = m.x - grid_center.x, mz = m.y - grid_center.y;
			ocean += kr * _ocean_height_at(false, mx, mz, _ocean_fade_at(mx, mz));
		}
	}
	const float beyond = (open_sea_beyond && _open_beyond()) ? Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(x / active_domain_size.x), Math::abs(z / active_domain_size.y)))) : 0.0f;
	// Wakes, everywhere (as the shader draws them).
	float wake = 0.0f;
	for (int i = 0; i < MAX_WAKES; i++) {
		if (wakes[i] == p_wake) {
			continue;
		}
		const PhysXWaterWake3D *w = ObjectDB::get_instance<PhysXWaterWake3D>(wakes[i]);
		if (w != nullptr) {
			const float out = Math::smoothstep(0.46f, 0.5f, float(MAX(Math::abs(x / active_domain_size.x), Math::abs(z / active_domain_size.y))));
			wake += w->sample_height(p_world_pos) * Math::lerp(1.0f, out, w->get_shore_grid_fade());
		}
	}
	// Not over dry sand (as the shader): fades out over the last 30 cm of depth.
	if (wake != 0.0f && !cell_depth.is_empty()) {
		wake *= Math::smoothstep(0.0f, 0.3f, Math::lerp(_bilinear_sample(cell_depth, grid_resolution, active_domain_size, x, z), 1000.0f, beyond));
	}
	return p_origin_y + ripple + ocean + wake + _shore_eta_at(x, z);
}

bool PhysXWaterSurface3D::_open_beyond() const {
	return surface_mesh.is_null() && render_extent > MAX(domain_size.x, domain_size.y);
}

bool PhysXWaterSurface3D::_inside_render_extent(float p_rel_x, float p_rel_z) const {
	return Math::abs(p_rel_x) <= render_extent * 0.5f && Math::abs(p_rel_z) <= render_extent * 0.5f;
}

bool PhysXWaterSurface3D::is_wet(Vector3 p_world_pos) const {
	const float rel_x = p_world_pos.x - grid_center.x;
	const float rel_z = p_world_pos.z - grid_center.y;
	if (_open_beyond() && !_inside_render_extent(rel_x, rel_z)) {
		return false; // past the drawn surface
	}
	if (cell_depth.is_empty()) {
		return true;
	}
	float ground;
	if (_shore_ground_at(p_world_pos.x, p_world_pos.z, ground)) {
		return _level() - ground > 0.0f;
	}
	const int n = grid_resolution;
	if (cell_depth.size() != n * n) {
		return false;
	}
	int gx = (int)Math::floor((rel_x / active_domain_size.x + 0.5f) * n);
	int gz = (int)Math::floor((rel_z / active_domain_size.y + 0.5f) * n);
	if (gx < 0 || gz < 0 || gx >= n || gz >= n) {
		if (!_open_beyond()) {
			return false;
		}
		if (open_sea_beyond) {
			return true; // open, deep sea past the square
		}
		// Open water past the simulated square carries the edge's seabed on
		// outward, as the shader draws it: the sea side stays sea, the beach
		// side stays sand.
		gx = CLAMP(gx, 0, n - 1);
		gz = CLAMP(gz, 0, n - 1);
	}
	return cell_depth[gz * n + gx] > 0.0f;
}

// Bilinear over the seabed's cells with wall cells (WALL_DEPTH, outside a surface_mesh footprint) read as dry
// ground a metre above the water, so a wall does not drag its neighbours ten kilometres down.
float PhysXWaterSurface3D::_rest_depth_at(float p_rel_x, float p_rel_z) const {
	float ground;
	if (_shore_ground_at(p_rel_x + grid_center.x, p_rel_z + grid_center.y, ground)) {
		return _level() - ground;
	}
	const int n = grid_resolution;
	if (cell_depth.is_empty() || cell_depth.size() != n * n) {
		return depth;
	}
	const bool outside = Math::abs(p_rel_x) > 0.5f * active_domain_size.x || Math::abs(p_rel_z) > 0.5f * active_domain_size.y;
	if (outside && open_sea_beyond && _open_beyond()) {
		return depth;
	}
	const float gx = (p_rel_x / active_domain_size.x + 0.5f) * n - 0.5f;
	const float gz = (p_rel_z / active_domain_size.y + 0.5f) * n - 0.5f;
	const int x0 = CLAMP((int)Math::floor(gx), 0, n - 1);
	const int z0 = CLAMP((int)Math::floor(gz), 0, n - 1);
	const int x1 = MIN(x0 + 1, n - 1);
	const int z1 = MIN(z0 + 1, n - 1);
	const float fx = CLAMP(gx - (float)x0, 0.0f, 1.0f);
	const float fz = CLAMP(gz - (float)z0, 0.0f, 1.0f);
	const float *cd = cell_depth.ptr();
	auto at = [cd, n](int p_x, int p_z) { const float v = cd[p_z * n + p_x]; return v <= 0.5f * WaterSolver::WALL_DEPTH ? -1.0f : v; };
	return Math::lerp(Math::lerp(at(x0, z0), at(x1, z0), fx), Math::lerp(at(x0, z1), at(x1, z1), fx), fz);
}

float PhysXWaterSurface3D::sample_depth(Vector3 p_world_pos) const {
	const float rest_y = _origin_y() + _level();
	float h = sample_height(p_world_pos);
	if (!Math::is_finite(h)) {
		h = rest_y;
	}
	return _rest_depth_at(p_world_pos.x - grid_center.x, p_world_pos.z - grid_center.y) + (h - rest_y);
}

Vector2 PhysXWaterSurface3D::sample_swash(Vector3 p_world_pos) const {
	swash_queried.set();
	Vector<float> wet;
	Vector<float> run_up;
	int n = 0;
	int n_run = 0;
	uint64_t serial = 0;
	if (!solver.get_wetness_grid(wet, n, serial) || !solver.get_run_up_grid(run_up, n_run) || n != n_run) {
		return Vector2();
	}
	const float rel_x = p_world_pos.x - grid_center.x;
	const float rel_z = p_world_pos.z - grid_center.y;
	if (Math::abs(rel_x) > 0.5f * active_domain_size.x || Math::abs(rel_z) > 0.5f * active_domain_size.y) {
		return Vector2();
	}
	// The swash texture keeps the run-up's level (m above still water); the film is that level over the ground
	// here (the ground stands -depth above still water), none past where the run-up reaches.
	const float level = _bilinear_sample(run_up, n, active_domain_size, rel_x, rel_z);
	const float ground = -_rest_depth_at(rel_x, rel_z);
	return Vector2(ground > 0.0f ? MAX(level - ground, 0.0f) : 0.0f, CLAMP(_bilinear_sample(wet, n, active_domain_size, rel_x, rel_z), 0.0f, 1.0f));
}

Vector<Vector2> PhysXWaterSurface3D::_collect_footprint() const {
	Vector<Vector2> tris;
	if (surface_mesh.is_null()) {
		return tris;
	}
	// Only up-facing triangles: a closed mesh (a baked CSG disc has a top and
	// a bottom) would otherwise cover its footprint twice. A mesh with no
	// up-facing triangles at all (flipped winding) falls back to every face.
	const real_t up = plane_mesh_xz_winding();
	const Vector<Face3> faces = surface_mesh->get_faces();
	Vector<Vector2> any_facing;
	for (const Face3 &f : faces) {
		const Vector2 a(f.vertex[0].x, f.vertex[0].z);
		const Vector2 b(f.vertex[1].x, f.vertex[1].z);
		const Vector2 c(f.vertex[2].x, f.vertex[2].z);
		const real_t area = (b - a).cross(c - a);
		if (Math::abs(area) < (real_t)1e-8) {
			continue; // no X/Z area (degenerate, or a vertical face)
		}
		Vector<Vector2> &dst = (area * up > 0) ? tris : any_facing;
		dst.push_back(a);
		dst.push_back(b);
		dst.push_back(c);
	}
	if (tris.is_empty()) {
		return any_facing;
	}
	return tris;
}

PackedByteArray PhysXWaterSurface3D::_rasterize_wet_mask(const Vector<Vector2> &p_tris, Vector2 p_center, Vector2 p_domain, int p_n) {
	// A cell is wet when its center lies inside any footprint triangle -- the
	// same cell-centre convention as water_ripple.glsl's xz.
	PackedByteArray mask;
	mask.resize(p_n * p_n);
	memset(mask.ptrw(), 0, mask.size());
	uint8_t *mw = mask.ptrw();
	const Vector2 cell = p_domain / (real_t)p_n;
	const Vector2 grid_min = p_center - p_domain * 0.5f;
	for (int t = 0; t + 2 < p_tris.size(); t += 3) {
		const Vector2 a = p_tris[t], b = p_tris[t + 1], c = p_tris[t + 2];
		const Vector2 lo = a.min(b).min(c);
		const Vector2 hi = a.max(b).max(c);
		const int x0 = CLAMP((int)Math::floor((lo.x - grid_min.x) / cell.x), 0, p_n - 1);
		const int x1 = CLAMP((int)Math::floor((hi.x - grid_min.x) / cell.x), 0, p_n - 1);
		const int z0 = CLAMP((int)Math::floor((lo.y - grid_min.y) / cell.y), 0, p_n - 1);
		const int z1 = CLAMP((int)Math::floor((hi.y - grid_min.y) / cell.y), 0, p_n - 1);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				const Vector2 p = grid_min + Vector2(x + 0.5f, z + 0.5f) * cell;
				if (point_in_triangle(p, a, b, c)) {
					mw[z * p_n + x] = 1;
				}
			}
		}
	}
	return mask;
}

Ref<Mesh> PhysXWaterSurface3D::_build_extended_plane(Vector2 p_inner, int p_inner_cells, real_t p_extent, real_t p_near_step) const {
	// A regular grid of (2K+1)^2 vertices whose square rings are spread out
	// from the center: rings up to K0 are the simulated span at uniform
	// spacing, and each ring past it is 15% further out than the step before
	// -- detail where the waves are simulated, a few hundred rings out to the
	// horizon. Spacing grows with the ring (distance from the center), the
	// same along X and Z. (A per-axis spacing left the simulated span's fine
	// columns/rows running out to the horizon as two strips of fine mesh
	// along the axes, and the same waves looked different either side of
	// each strip's edge: a seam straight out to sea.)
	const int k0 = MAX(p_inner_cells / 2, 1);
	const Vector2 half_inner = p_inner * 0.5f;
	const real_t max_half = MAX(half_inner.x, half_inner.y);
	// radius[c]: ring c's half-size, in units of the inner step (ring c <= k0: c).
	LocalVector<real_t> radius;
	for (int c = 0; c <= k0; c++) {
		radius.push_back((real_t)c);
	}
	{
		const real_t limit = (p_extent * 0.5f) / max_half * (real_t)k0;
		real_t r = (real_t)k0;
		real_t step = 1.0f;
		while (r < limit) {
			step *= 1.15f;
			r = MIN(r + step, limit);
			radius.push_back(r);
		}
	}
	// With a near step: the rings' half-sizes in metres instead. From p_near_step at the centre (the camera)
	// each step is NEAR_MESH_GROWTH longer than the one inside it (spacing proportional to distance, as a
	// geometry clipmap's: Losasso and Hoppe 2004) until it reaches the even core's spacing; then the core's
	// spacing out to the core's edge and the usual 15% growth past it, so no ring is coarser than without it.
	real_t unit_x = half_inner.x / (real_t)k0;
	real_t unit_z = half_inner.y / (real_t)k0;
	if (p_near_step > 0.0f) {
		const real_t core_step = MIN(unit_x, unit_z);
		radius.clear();
		radius.push_back(0.0f);
		const real_t limit = p_extent * 0.5f;
		real_t r = 0.0f;
		real_t step = MIN(p_near_step, core_step);
		while (r < limit) {
			r = MIN(r + step, limit);
			radius.push_back(r);
			if (step < core_step) {
				step = MIN(step * (1.0f + NEAR_MESH_GROWTH), core_step);
			} else if (r >= max_half) {
				step *= 1.15f;
			}
		}
		unit_x = 1.0f;
		unit_z = 1.0f;
	}
	const int kmax = (int)radius.size() - 1;
	const int nx = 2 * kmax + 1;
	const int nz = nx;
	auto position = [&](int p_i, int p_j) {
		const int ai = p_i < 0 ? -p_i : p_i;
		const int aj = p_j < 0 ? -p_j : p_j;
		const int ring = ai > aj ? ai : aj;
		const real_t scale = ring == 0 ? (real_t)1.0 : radius[ring] / (real_t)ring;
		return Vector2((real_t)p_i * scale * unit_x, (real_t)p_j * scale * unit_z);
	};

	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	verts.resize(nx * nz);
	normals.resize(nx * nz);
	uvs.resize(nx * nz);
	for (int j = 0; j < nz; j++) {
		for (int i = 0; i < nx; i++) {
			const int k = j * nx + i;
			const Vector2 xz = position(i - kmax, j - kmax);
			verts.set(k, Vector3(xz.x, 0.0f, xz.y));
			normals.set(k, Vector3(0, 1, 0));
			uvs.set(k, xz / p_extent + Vector2(0.5f, 0.5f));
		}
	}
	const bool flip = plane_mesh_xz_winding() < 0;
	PackedInt32Array indices;
	indices.resize((nx - 1) * (nz - 1) * 6);
	int w = 0;
	for (int j = 0; j < nz - 1; j++) {
		for (int i = 0; i < nx - 1; i++) {
			const int a = j * nx + i;
			const int b = a + 1;
			const int c = a + nx;
			const int d = c + 1;
			// (a, b, d) has a positive X/Z cross product; flip to PlaneMesh's.
			const int tri[6] = { a, flip ? d : b, flip ? b : d, a, flip ? c : d, flip ? d : c };
			for (int t = 0; t < 6; t++) {
				indices.set(w++, tri[t]);
			}
		}
	}
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

Ref<Mesh> PhysXWaterSurface3D::_build_footprint_mesh(const Vector<Vector2> &p_tris, const Rect2 &p_bounds, int p_cells) const {
	// Resample the footprint into an even grid so the height fields have
	// vertices to displace everywhere (a CSG disc is a fan of long slivers
	// with no interior vertices). Cells no triangle edge passes through are
	// whole quads, kept or dropped by their center; cells an edge touches are
	// clipped against each overlapping triangle. A quad cell's edges are
	// never crossed by a triangle edge, so they carry no extra vertices and
	// meet their clipped neighbors without T-junctions.
	const real_t side = MAX(p_bounds.size.x, p_bounds.size.y);
	const real_t cs = side / (real_t)MAX(p_cells, 1);
	const int nx = MAX((int)Math::ceil(p_bounds.size.x / cs), 1);
	const int nz = MAX((int)Math::ceil(p_bounds.size.y / cs), 1);
	const Vector2 origin = p_bounds.position;

	const int tri_count = p_tris.size() / 3;
	LocalVector<LocalVector<int>> cell_tris;
	cell_tris.resize(nx * nz);
	LocalVector<uint8_t> edge_cell;
	edge_cell.resize(nx * nz);
	memset(edge_cell.ptr(), 0, edge_cell.size());
	const real_t eps = cs * (real_t)1e-4;
	auto cell_range = [&](const Vector2 &p_lo, const Vector2 &p_hi, int &r_x0, int &r_x1, int &r_z0, int &r_z1) {
		r_x0 = CLAMP((int)Math::floor((p_lo.x - eps - origin.x) / cs), 0, nx - 1);
		r_x1 = CLAMP((int)Math::floor((p_hi.x + eps - origin.x) / cs), 0, nx - 1);
		r_z0 = CLAMP((int)Math::floor((p_lo.y - eps - origin.y) / cs), 0, nz - 1);
		r_z1 = CLAMP((int)Math::floor((p_hi.y + eps - origin.y) / cs), 0, nz - 1);
	};
	for (int t = 0; t < tri_count; t++) {
		const Vector2 v[3] = { p_tris[t * 3], p_tris[t * 3 + 1], p_tris[t * 3 + 2] };
		int x0, x1, z0, z1;
		cell_range(v[0].min(v[1]).min(v[2]), v[0].max(v[1]).max(v[2]), x0, x1, z0, z1);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				cell_tris[z * nx + x].push_back(t);
			}
		}
		for (int e = 0; e < 3; e++) {
			const Vector2 p0 = v[e], p1 = v[(e + 1) % 3];
			cell_range(p0.min(p1), p0.max(p1), x0, x1, z0, z1);
			for (int z = z0; z <= z1; z++) {
				for (int x = x0; x <= x1; x++) {
					const Vector2 bmin = origin + Vector2(x, z) * cs - Vector2(eps, eps);
					const Vector2 bmax = origin + Vector2(x + 1, z + 1) * cs + Vector2(eps, eps);
					if (segment_touches_box(p0, p1, bmin, bmax)) {
						edge_cell[z * nx + x] = 1;
					}
				}
			}
		}
	}

	const real_t plane_winding = plane_mesh_xz_winding();

	PackedVector3Array verts;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	HashMap<Vector2i, int> vertex_ids;
	auto vertex_id = [&](const Vector2 &p_v) {
		const Vector2i key((int)Math::round(p_v.x * 10000.0f), (int)Math::round(p_v.y * 10000.0f));
		if (const int *found = vertex_ids.getptr(key)) {
			return *found;
		}
		const int id = verts.size();
		verts.push_back(Vector3(p_v.x, 0.0f, p_v.y));
		normals.push_back(Vector3(0, 1, 0));
		uvs.push_back((p_v - origin) / side);
		vertex_ids.insert(key, id);
		return id;
	};
	auto add_triangle = [&](const Vector2 &p_a, Vector2 p_b, Vector2 p_c) {
		const real_t area = (p_b - p_a).cross(p_c - p_a);
		if (Math::abs(area) < cs * cs * (real_t)1e-6) {
			return;
		}
		if ((area < 0) != (plane_winding < 0)) {
			SWAP(p_b, p_c);
		}
		indices.push_back(vertex_id(p_a));
		indices.push_back(vertex_id(p_b));
		indices.push_back(vertex_id(p_c));
	};

	LocalVector<Vector2> poly;
	for (int z = 0; z < nz; z++) {
		for (int x = 0; x < nx; x++) {
			const int ci = z * nx + x;
			const Vector2 c00 = origin + Vector2(x, z) * cs;
			const Vector2 c10 = origin + Vector2(x + 1, z) * cs;
			const Vector2 c11 = origin + Vector2(x + 1, z + 1) * cs;
			const Vector2 c01 = origin + Vector2(x, z + 1) * cs;
			if (!edge_cell[ci]) {
				const Vector2 center = (c00 + c11) * 0.5f;
				bool inside = false;
				for (int t : cell_tris[ci]) {
					if (point_in_triangle(center, p_tris[t * 3], p_tris[t * 3 + 1], p_tris[t * 3 + 2])) {
						inside = true;
						break;
					}
				}
				if (inside) {
					add_triangle(c00, c10, c11);
					add_triangle(c00, c11, c01);
				}
				continue;
			}
			for (int t : cell_tris[ci]) {
				Vector2 tri[3] = { p_tris[t * 3], p_tris[t * 3 + 1], p_tris[t * 3 + 2] };
				if ((tri[1] - tri[0]).cross(tri[2] - tri[0]) < 0) {
					SWAP(tri[1], tri[2]);
				}
				poly.clear();
				poly.push_back(c00);
				poly.push_back(c10);
				poly.push_back(c11);
				poly.push_back(c01);
				clip_to_triangle(poly, tri);
				for (uint32_t i = 1; i + 1 < poly.size(); i++) {
					add_triangle(poly[0], poly[i], poly[i + 1]);
				}
			}
		}
	}

	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	if (indices.is_empty()) {
		return mesh;
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = verts;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_INDEX] = indices;
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	return mesh;
}

void PhysXWaterSurface3D::submit_sphere(int p_owner, Vector3 p_world_pos, float p_radius, float p_strength) {
	solver.submit_sphere((uint64_t)p_owner, p_world_pos, p_radius, p_strength);
}

void PhysXWaterSurface3D::clear_sphere(int p_owner) {
	solver.clear_sphere((uint64_t)p_owner);
}

void PhysXWaterSurface3D::submit_impulse(Vector3 p_world_pos, float p_radius, float p_strength) {
	solver.submit_impulse(p_world_pos, p_radius, p_strength);
}

bool PhysXWaterSurface3D::submit_wave(Vector3 p_world_pos, Vector3 p_direction, float p_height, float p_period, float p_width) {
	const Vector2 rel = Vector2(p_world_pos.x, p_world_pos.z) - solver.get_grid_center();
	const Vector2 half = solver.get_domain_size() * 0.5f;
	if (Math::abs(rel.x) >= half.x || Math::abs(rel.y) >= half.y) {
		return false;
	}
	const float h = sample_depth(p_world_pos);
	if (!(h > 0.0f) || p_period <= 0.0f || p_height <= 0.0f) {
		return false;
	}
	const float c = Math::sqrt(9.81f * h);
	const float cell = solver.get_domain_size().x / float(MAX(grid_resolution, 1));
	// At least eight cells long, or the grid smears it into a splash.
	const float wavelength = MAX(c * p_period, 8.0f * cell);
	return solver.submit_wave(p_world_pos, Vector2(p_direction.x, p_direction.z), MIN(p_height, 0.78f * h), wavelength, c, MAX(p_width, 2.0f * cell));
}

// Measurement switches for the path tracer's cost of the sea (docs/ideas/water.md "The sea's trace cost"), read
// once: WATER_RT_ANYHIT=full runs the whole shoreline test on every candidate (as before the deep-water early out),
// =opaque traces the surface with no any-hit at all (the shoreline cut-out is lost: for timing only).
static String _water_rt_debug_defines() {
	static const String defines = []() {
		const String mode = OS::get_singleton()->get_environment("WATER_RT_ANYHIT");
		if (mode == "full") {
			return String("#define WATER_RT_FULL_ANYHIT\n");
		}
		if (mode == "opaque") {
			return String("#define WATER_RT_OPAQUE\n");
		}
		return String();
	}();
	return defines;
}

// The features this surface's last run of the same scene ended with, from the world cache: a feature that joins after
// the first draw drops the variant whose pipelines are compiling, and the renderer waits for each of them before it
// lets the variant go (PipelineHashMapRD::clear_pipelines()). On the 4090 that was 42 s of the valley's load (two
// water pipelines of ~20 s), and the new variant then compiled again. Starting from the last run's set compiles the
// final variant once. The picture is the same either way: a feature compiled in draws nothing until the node turns
// its uniform on (see "Feature variants" in the shader), so a guess too wide costs only compile time, and one too
// narrow is what happened before. Keyed on the code, the node's path, the main scene and the command line.
static constexpr const char *FEATURES_STAGE = "water_shader_features_v1";

void PhysXWaterSurface3D::_seed_shader_features() {
#ifdef MODULE_TERRAIN_DEFORM_ENABLED
	if (!features_cache_name.is_empty() || Engine::get_singleton()->is_editor_hint() || !is_inside_tree() || !WorldCache::is_enabled() || !GLOBAL_GET_CACHED(bool, "physics/physx_3d/water/shader_feature_variants")) {
		return;
	}
	WorldCacheKey key(FEATURES_STAGE);
	const CharString path = String(get_path()).utf8();
	key.array(path.get_data(), path.length());
	const CharString scene = String(GLOBAL_GET("application/run/main_scene")).utf8();
	key.array(scene.get_data(), scene.length());
	// The run's arguments, less those naming where its results go or how long it runs (a bench's --out differs every
	// shot): a miss only costs what this saves.
	for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
		const String name = a.get_slicec('=', 0);
		if (name.contains("out") || name.contains("shot") || name.contains("frame") || name.contains("perf") || name.contains("still") || name.begins_with("--ab")) {
			continue;
		}
		const CharString c = a.utf8();
		key.array(c.get_data(), c.length());
	}
	features_cache_name = key.finish();
	uint32_t f = 0;
	if (WorldCache::load(FEATURES_STAGE, features_cache_name, reinterpret_cast<uint8_t *>(&f), sizeof(f))) {
		const uint32_t known = SHADER_FEATURE_SHORE_WAVES | SHADER_FEATURE_DETAIL | SHADER_FEATURE_CONTACT_FOAM | SHADER_FEATURE_FLOW | SHADER_FEATURE_SHORE_GROUND | SHADER_FEATURE_VERTEX_NORMALS;
		shader_features |= f & known;
		seen_underwater = f & SEEN_UNDERWATER;
		print_verbose(vformat("PhysXWaterSurface3D: %s starts with shader features %d from its last run.", String(get_path()), shader_features));
	}
#endif
}

#ifdef MODULE_TERRAIN_DEFORM_ENABLED
static void store_features(const String &p_name, uint32_t p_features) {
	WorldCache::store(FEATURES_STAGE, p_name, reinterpret_cast<const uint8_t *>(&p_features), sizeof(p_features));
}
#endif

// Writing a file, and keeping the cache within its budget, is a worker's: a frame would show it.
void PhysXWaterSurface3D::_store_shader_features() {
#ifdef MODULE_TERRAIN_DEFORM_ENABLED
	if (!features_cache_name.is_empty()) {
		const uint32_t f = shader_features | shader_features_pending | (seen_underwater ? SEEN_UNDERWATER : 0);
		if (features_store_task != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(features_store_task); // The later write wins.
		}
		features_store_task = WorkerThreadPool::get_singleton()->add_task(callable_mp_static(&store_features).bind(features_cache_name, f), false, "WaterFeatures");
	}
#endif
}

String PhysXWaterSurface3D::_water_src(uint32_t p_features) const {
	return _water_rt_debug_defines() + water_variant_defines(p_features) + water_shader_src();
}

bool PhysXWaterSurface3D::_water_shader_is_own() const {
	if (water_material.is_null() || water_material->get_shader().is_null()) {
		return false;
	}
	if (settled_shader.is_valid() && water_material->get_shader() == settled_shader) {
		return true;
	}
	const String code = water_material->get_shader()->get_code();
	if (code.ptr() != own_shader_code.ptr() || own_shader_features != shader_features) {
		own_shader = code == _water_src();
		own_shader_code = code;
		own_shader_features = shader_features;
	}
	return own_shader;
}

// A feature the node turns on joins its shader's variant (and the lips' and underwater passes' built from it). It
// stays in once in, so a feature switched on and off again costs one compile, not one each time.
void PhysXWaterSurface3D::_set_shader_feature(uint32_t p_feature, bool p_on) {
	if (!p_on || ((shader_features | shader_features_pending) & p_feature) || water_material.is_null()) {
		return;
	}
	print_verbose(vformat("PhysXWaterSurface3D: shader feature %d joins its variant (process frame %d).", p_feature, (int64_t)Engine::get_singleton()->get_process_frames()));
	const bool own = _water_shader_is_own();
	if (own && features_settling == 0 && ShaderReplacement::is_wanted()) {
		shader_features_pending |= p_feature;
		_store_shader_features();
		_prepare_variant();
		return;
	}
	shader_features |= p_feature;
	_store_shader_features();
	if (!own) {
		return; // a shader of the user's own
	}
	// Not drawn yet, or every frame counts: at once.
	LocalVector<VariantMaterial> materials;
	_variant_materials(materials);
	for (VariantMaterial &m : materials) {
		m.material->set_shader(water_shared_shader(m.defines + _water_src()));
	}
}

bool PhysXWaterSurface3D::_lab_wants_old_mirror() const {
	return bool(ProjectSettings::get_singleton()->get_setting("rendering/shading/lab_old_mirror", false));
}

bool PhysXWaterSurface3D::_settled_wanted() const {
	return GLOBAL_GET_CACHED(bool, "physics/physx_3d/water/settled_uniforms") && ShaderReplacement::is_wanted() && !Engine::get_singleton()->is_editor_hint();
}

// No weather: no gusts to look for, and with no RainFall3D either no rain, whose rings are the longest single piece of
// the shader.
void PhysXWaterSurface3D::_settled_weather() {
	const bool weather = WorldContracts::weather()->has_provider();
	const Pair<const char *, bool> possible[] = { { "weather_possible", weather }, { "rain_possible", weather || WorldContracts::fallback_rain > 0.0f } };
	for (const Pair<const char *, bool> &p : possible) {
		if (water_material->get_shader_parameter(p.first) != Variant(p.second)) {
			water_material->set_shader_parameter(p.first, p.second);
		}
	}
}

void PhysXWaterSurface3D::_settled_read(const Ref<Shader> &p_general) {
	settled.read(p_general->get_code());
	// A dive must show in its own frame, and its passes have their own values.
	settled.leave_open_group("underwater_");
	settled.leave_open_group("lip_"); // The lips' material has its own values of these.
	// Measured while the scene runs: their last digits differ from run to run and from GPU to GPU, and a shader recorded on
	// one machine must be the one that the next asks for.
	for (const char *name : { "water_time", "foam_crest_threshold", "surface_top", "crest_sigma", "raster_sky_irradiance" }) {
		settled.leave_open(name, true);
	}
	// What the surface itself sets once the sun is found, the sky is baked and the bodies in its water move.
	for (const char *name : { "wake_rect_0", "wake_rect_1", "wake_rect_2", "wake_rect_3", "wake_top", "body_foam_rect", "raster_reflections", "raster_sky_energy", "raster_sun_travel", "raster_sun_irradiance", "raster_lamp_count", "water_clip_count", "water_clip_bounds" }) {
		settled.leave_open(name, false);
	}
	_settled_leave_possible();
	settled.look(water_material, true);
}

// What the scene can still set stays a uniform by what is in the scene, not by whether it was set yet: when a wake starts
// depends on the run.
void PhysXWaterSurface3D::_settled_leave_possible() {
	bool any_wake = false;
	for (int i = 0; i < MAX_WAKES; i++) {
		if (ObjectDB::get_instance(wakes[i]) != nullptr) {
			settled.leave_open("wake_rect_" + itos(i), true);
			any_wake = true;
		}
	}
	if (any_wake) {
		settled.leave_open(SNAME("wake_top"), true);
	}
	if (body_foam > 0.0f) {
		settled.leave_open(SNAME("body_foam_rect"), true);
	}
	if (is_inside_tree() && get_tree()->has_group(SNAME("water_clippers"))) {
		settled.leave_open(SNAME("water_clip_count"), true);
		settled.leave_open(SNAME("water_clip_bounds"), true);
	}
	if (WaterRasterReflections::has_lamps(this)) {
		settled.leave_open(SNAME("raster_lamp_count"), true);
	}
}

void PhysXWaterSurface3D::_settled_start(bool p_draft) {
	settled_draft = p_draft;
	settled_dirty = false;
	_settled_leave_possible();
	_settled_replace(Ref<Shader>(), callable_mp(this, &PhysXWaterSurface3D::_settled_ready));
}

// Every material built from the water shader, from the settled source or from p_general's.
void PhysXWaterSurface3D::_settled_replace(const Ref<Shader> &p_general, const Callable &p_ready) {
	const String source = p_general.is_valid() ? p_general->get_code() : settled.make(settled_draft);
	LocalVector<VariantMaterial> materials;
	_variant_materials(materials);
	settled_replacement.instantiate();
	settled_replacement_general = p_general.is_valid();
	settled_replacement_defines.clear();
	for (const VariantMaterial &m : materials) {
		const String code = m.defines + (lab_old_mirror ? "#define LAB_OLD_MIRROR\n" : "") + source;
		Ref<Shader> shader = water_shared_shader_find(code);
		const bool compiled = shader.is_valid();
		if (!compiled) {
			shader.instantiate();
		}
		if (m.material == water_material && settled_first) {
			settled_replacement->add_for_mesh(shader, mesh_instance->get_mesh(), true, compiled ? String() : code);
		} else {
			settled_replacement->add(shader, m.material->get_shader()->get_rid(), compiled ? String() : code);
		}
		settled_replacement_defines.push_back(m.defines);
	}
	settled_replacement->start(p_ready);
}

// The surface's first frame. With settled uniforms it waits for that shader and is not drawn with the general one before:
// a phone compiles the general one for 7 to 13 seconds, twice, the settled one for about one.
void PhysXWaterSurface3D::_show_surface() {
	if (mesh_instance == nullptr) {
		return;
	}
	if (_settled_wanted() && _water_shader_is_own() && water_material->get_shader() != settled_shader && mesh_instance->get_mesh().is_valid() && mesh_instance->get_mesh()->get_surface_count() > 0) {
		_settled_weather();
		general_shader = water_material->get_shader();
		_settled_read(general_shader);
		settled_first = true;
		_settled_start(true);
		return;
	}
	mesh_instance->set_material_override(water_material);
	mesh_instance->set_visible(true);
}

// Watches the material's uniforms, and gives the surface a shader with those that keep still as constants. A constant that
// changes after all becomes a uniform for good: that shader is made in the background, and the new value shows once it is
// there.
void PhysXWaterSurface3D::_update_settled(double p_delta) {
	constexpr double WATCH = 3.0; // s, long enough for the first bakes and readbacks to land
	constexpr int WATCH_FRAMES = 60;
	constexpr double GATHER = 0.25; // s, for changes that come together
	if (!_settled_wanted() || settled_returns > MAX_SETTLED_RETURNS) {
		if (water_material.is_valid()) { // no longer kept up to date
			for (const char *possible : { "rain_possible", "weather_possible" }) {
				if (water_material->get_shader_parameter(possible) == Variant(false)) {
					water_material->set_shader_parameter(possible, true);
				}
			}
		}
		_settled_undo();
		return;
	}
	if (!_water_shader_is_own()) {
		if (settled_first) {
			_settled_undo(); // The user's own is drawn at once.
		}
		return;
	}
	_settled_weather();
	const Ref<Shader> now = water_material->get_shader();
	if (now != settled_shader && now != general_shader) {
		// A new general shader, put in at once: every frame counted, or it is the first.
		if (settled_replacement.is_valid()) {
			settled_replacement->cancel();
			settled_replacement.unref();
		}
		settled_shader.unref();
		general_shader = now;
		_settled_read(now);
		settled_wait = WATCH;
		settled_wait_frames = WATCH_FRAMES;
		if (settled_first) {
			_settled_start(true);
		}
		return;
	}
	const bool made = settled_first || settled_shader.is_valid() || settled_replacement.is_valid();
	if (!made && (features_settling > 0 || variant_replacement.is_valid())) {
		// Still setting up, or about to be of another shader: what is set now was set once, it does not keep changing.
		settled.look(water_material, true);
		settled_wait = WATCH;
		settled_wait_frames = WATCH_FRAMES;
		return;
	}
	if (settled.look(water_material, false) && made && !settled_dirty) {
		settled_dirty = true;
		settled_wait = GATHER;
		settled_wait_frames = 1;
		if (settled_replacement.is_valid() && !settled_first) {
			settled_replacement->cancel(); // out of date before it is drawn
			settled_replacement.unref();
		}
	}
	if (settled_replacement.is_valid() || variant_replacement.is_valid() || features_settling > 0) {
		return; // being made
	}
	if (settled_shader.is_valid() && !settled_dirty && !settled_draft) {
		if (lab_old_mirror != _lab_wants_old_mirror()) { // Phone lab: the same constants, the other march.
			lab_old_mirror = !lab_old_mirror;
			print_line(vformat("LAB_MIRROR %s", lab_old_mirror ? "old" : "new"));
			_settled_start(false);
		}
		return; // drawn
	}
	settled_wait -= p_delta;
	if (--settled_wait_frames > 0 || settled_wait > 0.0) {
		return;
	}
	if (!settled_dirty && (breaker_first_use.replacement.is_valid() || underwater_first_use.replacement.is_valid())) {
		return; // The lips or the underwater passes are being made from the shader drawn now.
	}
	if (settled_dirty && ++settled_returns > MAX_SETTLED_RETURNS) {
		return; // the next look goes back to the general shader
	}
	_settled_start(settled_dirty);
}

bool PhysXWaterSurface3D::is_shader_ready() const {
	if (mesh_instance == nullptr || water_material.is_null() || mesh_instance->get_material_override() != water_material) {
		return false; // not drawn yet
	}
	if (features_settling > 0 || variant_replacement.is_valid() || settled_replacement.is_valid() || breaker_first_use.replacement.is_valid() || underwater_first_use.replacement.is_valid()) {
		return false; // being made
	}
	if (!_settled_wanted() || !_water_shader_is_own() || settled_returns > MAX_SETTLED_RETURNS) {
		return true;
	}
	return settled_shader.is_valid() && water_material->get_shader() == settled_shader && !settled_draft && !settled_dirty && lab_old_mirror == _lab_wants_old_mirror();
}

void PhysXWaterSurface3D::_settled_ready() {
	const Ref<ShaderReplacement> prepared = settled_replacement;
	settled_replacement.unref();
	if (water_material.is_null() || (water_material->get_shader() != general_shader && water_material->get_shader() != settled_shader)) {
		return; // The next look starts over.
	}
	LocalVector<VariantMaterial> materials;
	_variant_materials(materials);
	if (!_variant_same(materials, settled_replacement_defines)) {
		for (uint32_t i = 0; i < settled_replacement_defines.size(); i++) {
			water_shared_shader_add(prepared->get_shader(i));
		}
		_settled_start(settled_draft);
		return;
	}
	_settled_draw(water_shared_shader_add(prepared->get_shader(0)));
	_variant_set(materials, prepared, 1);
}

void PhysXWaterSurface3D::_settled_draw(const Ref<Shader> &p_shader) {
	settled_shader = p_shader;
	water_material->set_shader(settled_shader);
	if (!settled_dirty) {
		settled_wait = 3.0;
		settled_wait_frames = 60;
	}
	if (settled_first) {
		settled_first = false;
		if (mesh_instance != nullptr) {
			mesh_instance->set_material_override(water_material);
			mesh_instance->set_visible(true);
		}
	}
	print_verbose(vformat("PhysXWaterSurface3D: %s draws with %d of %d uniforms as constants.", String(get_path()), settled.get_constants(), settled.get_uniforms()));
}

// Back to the general shader: compiled in the background first, as nothing drew with it so far. At once where every frame
// counts.
void PhysXWaterSurface3D::_settled_undo() {
	if (settled_first) { // not drawn yet
		settled_first = false;
		if (settled_replacement.is_valid()) {
			settled_replacement->cancel();
			settled_replacement.unref();
		}
		if (mesh_instance != nullptr) {
			mesh_instance->set_material_override(water_material);
			mesh_instance->set_visible(true);
		}
		return;
	}
	if (settled_shader.is_null() || variant_replacement.is_valid()) {
		return;
	}
	if (water_material.is_null() || water_material->get_shader() != settled_shader) {
		settled_shader.unref();
		return;
	}
	if (ShaderReplacement::is_wanted()) {
		if (settled_replacement.is_valid() && settled_replacement_general) {
			return; // on its way
		}
		if (settled_replacement.is_valid()) {
			settled_replacement->cancel();
		}
		print_verbose(vformat("PhysXWaterSurface3D: %s goes back to its general shader.", String(get_path())));
		_settled_replace(general_shader, callable_mp(this, &PhysXWaterSurface3D::_settled_general_ready));
		return;
	}
	_settled_general_ready();
}

void PhysXWaterSurface3D::_settled_general_ready() {
	const Ref<ShaderReplacement> prepared = settled_replacement;
	settled_replacement.unref();
	if (water_material.is_null() || water_material->get_shader() != settled_shader) {
		settled_shader.unref();
		return;
	}
	LocalVector<VariantMaterial> materials;
	_variant_materials(materials);
	if (prepared.is_valid() && prepared->is_pending()) {
		prepared->cancel();
	} else if (prepared.is_valid() && _variant_same(materials, settled_replacement_defines)) {
		settled_shader.unref();
		_variant_set(materials, prepared, 0);
		return;
	}
	const String source = general_shader->get_code();
	settled_shader.unref();
	for (const VariantMaterial &m : materials) {
		m.material->set_shader(water_shared_shader(m.defines + source));
	}
}

// The materials built from the water shader: the surface, the breakers' lips and the two underwater passes.
void PhysXWaterSurface3D::_variant_materials(LocalVector<VariantMaterial> &r_materials) const {
	r_materials.push_back({ water_material, String() });
	if (breaker_material.is_valid()) {
		r_materials.push_back({ breaker_material, _breaker_defines() });
	}
	if (underwater_fog_material.is_valid()) {
		r_materials.push_back({ underwater_fog_material, UNDERWATER_FOG_DEFINES });
	}
	if (underwater_surface_material.is_valid()) {
		r_materials.push_back({ underwater_surface_material, UNDERWATER_SURFACE_DEFINES });
	}
}

// The source the surface draws with: the lips and the underwater passes are built from the same one.
String PhysXWaterSurface3D::_drawn_src() const {
	return settled_shader.is_valid() ? settled_shader->get_code() : _water_src();
}

// Whether the surface's own shader is about to change: what is built from it now would be built twice.
bool PhysXWaterSurface3D::_first_use_waits() const {
	return _settled_wanted() && (features_settling > 0 || settled_first || settled_replacement.is_valid() || variant_replacement.is_valid());
}

void PhysXWaterSurface3D::_first_use_start(FirstUse &r_use) {
	r_use.replacement.instantiate();
	r_use.features = shader_features | shader_features_pending;
	r_use.source = settled_shader.is_valid() ? settled_shader->get_code() : _water_src(r_use.features);
}

bool PhysXWaterSurface3D::_first_use_fits(const FirstUse &p_use) const {
	return settled_shader.is_valid() ? p_use.source == settled_shader->get_code() : (shader_features & ~p_use.features) == 0;
}

void PhysXWaterSurface3D::_first_use_add(FirstUse &r_use, const String &p_defines, const Ref<Mesh> &p_mesh, bool p_traced) const {
	const String code = p_defines + r_use.source;
	Ref<Shader> shader = water_shared_shader_find(code);
	const bool compiled = shader.is_valid();
	if (!compiled) {
		shader.instantiate();
	}
	r_use.replacement->add_for_mesh(shader, p_mesh, p_traced, compiled ? String() : code);
}

void PhysXWaterSurface3D::_prepare_variant() {
	if (variant_replacement.is_valid()) {
		variant_replacement->cancel();
	}
	variant_replacement.instantiate();
	variant_replacement_defines.clear();
	LocalVector<VariantMaterial> materials;
	_variant_materials(materials);
	String src = _water_src(shader_features | shader_features_pending);
	if (settled_first || settled_shader.is_valid()) {
		// The settled source alone: the general one is long to compile, and would be drawn for a few seconds.
		if (settled_replacement.is_valid()) {
			settled_replacement->cancel();
			settled_replacement.unref();
		}
		variant_general = water_shared_shader(src);
		_settled_read(variant_general);
		settled_draft = true;
		settled_dirty = false;
		src = settled.make(true);
	}
	for (const VariantMaterial &m : materials) {
		const String code = m.defines + src;
		Ref<Shader> shader = water_shared_shader_find(code);
		const bool compiled = shader.is_valid();
		if (!compiled) {
			shader.instantiate();
		}
		if (m.material == water_material && settled_first) {
			variant_replacement->add_for_mesh(shader, mesh_instance->get_mesh(), true, compiled ? String() : code);
		} else {
			variant_replacement->add(shader, m.material->get_shader()->get_rid(), compiled ? String() : code);
		}
		variant_replacement_defines.push_back(m.defines);
	}
	variant_replacement->start(callable_mp(this, &PhysXWaterSurface3D::_variant_ready));
}

void PhysXWaterSurface3D::_variant_ready() {
	const Ref<ShaderReplacement> prepared = variant_replacement;
	variant_replacement.unref();
	if (!_water_shader_is_own()) {
		shader_features |= shader_features_pending;
		shader_features_pending = 0;
		variant_general.unref();
		return; // The user gave it a shader of their own meanwhile.
	}
	LocalVector<VariantMaterial> materials;
	_variant_materials(materials);
	if (!_variant_same(materials, variant_replacement_defines)) {
		// A breaker or a dive added a material. Those compiled so far are shared, so they are found again.
		for (uint32_t i = 0; i < variant_replacement_defines.size(); i++) {
			water_shared_shader_add(prepared->get_shader(i));
		}
		_prepare_variant();
		return;
	}
	shader_features |= shader_features_pending;
	shader_features_pending = 0;
	if (variant_general.is_valid()) {
		general_shader = variant_general;
		variant_general.unref();
		_settled_draw(water_shared_shader_add(prepared->get_shader(0)));
		_variant_set(materials, prepared, 1);
	} else {
		_variant_set(materials, prepared, 0);
	}
}

// Whether the materials are still those the shaders were made for.
bool PhysXWaterSurface3D::_variant_same(const LocalVector<VariantMaterial> &p_materials, const LocalVector<String> &p_defines) const {
	if (p_materials.size() != p_defines.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_materials.size(); i++) {
		if (p_materials[i].defines != p_defines[i]) {
			return false;
		}
	}
	return true;
}

void PhysXWaterSurface3D::_variant_set(const LocalVector<VariantMaterial> &p_materials, const Ref<ShaderReplacement> &p_prepared, uint32_t p_from) {
	for (uint32_t i = p_from; i < p_materials.size(); i++) {
		p_materials[i].material->set_shader(water_shared_shader_add(p_prepared->get_shader(i)));
	}
	if (breaker_material.is_valid()) {
		_copy_breaker_params();
	}
	if (underwater_fog_material.is_valid()) {
		_copy_underwater_params();
	}
}
