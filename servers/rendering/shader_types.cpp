/**************************************************************************/
/*  shader_types.cpp                                                      */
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

#include "shader_types.h"

#ifdef DEV_ENABLED
#include "scene/resources/shader.h"
#endif

const HashMap<StringName, ShaderLanguage::FunctionInfo> &ShaderTypes::get_functions(RSE::ShaderMode p_mode) const {
	return shader_modes[p_mode].functions;
}

const Vector<ShaderLanguage::ModeInfo> &ShaderTypes::get_modes(RSE::ShaderMode p_mode) const {
	return shader_modes[p_mode].modes;
}

const Vector<ShaderLanguage::ModeInfo> &ShaderTypes::get_stencil_modes(RSE::ShaderMode p_mode) const {
	return shader_modes[p_mode].stencil_modes;
}

const HashSet<String> &ShaderTypes::get_types() const {
	return shader_types;
}

const List<String> &ShaderTypes::get_types_list() const {
	return shader_types_list;
}

void ShaderTypes::add_raster_ray_renames(HashMap<StringName, String> &r_renames) {
	r_renames["RAY_IS_PRIMARY"] = "true";
	r_renames["RAY_IS_SHADOW"] = "false";
	r_renames["RAY_IS_DIFFUSE"] = "false";
	r_renames["RAY_IS_SPECULAR"] = "false";
	r_renames["RAY_IS_SINGULAR"] = "true";
	r_renames["RAY_BOUNCES"] = "0";
	r_renames["RAY_DIFFUSE_BOUNCES"] = "0";
	r_renames["RAY_FOOTPRINT"] = "0.0";
	r_renames["RAY_PATH_FOOTPRINT"] = "0.0";
	r_renames["RAY_CHEAP_HIT"] = "false";
}

ShaderTypes *ShaderTypes::singleton = nullptr;

static ShaderLanguage::BuiltInInfo constt(ShaderLanguage::DataType p_type) {
	return ShaderLanguage::BuiltInInfo(p_type, true);
}

static ShaderLanguage::BuiltInInfo constvt(ShaderLanguage::DataType p_type, const Vector<ShaderLanguage::Scalar> &p_values) {
	return ShaderLanguage::BuiltInInfo(p_type, true, p_values);
}

ShaderTypes::ShaderTypes() {
	singleton = this;

	/*************** SPATIAL ***********************/

	ShaderLanguage::Scalar pi_scalar;
	pi_scalar.real = Math::PI;

	ShaderLanguage::Scalar tau_scalar;
	tau_scalar.real = Math::TAU;

	ShaderLanguage::Scalar e_scalar;
	e_scalar.real = Math::E;

	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["PREV_TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["EXPOSURE"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_SHADOW_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	// World size (m) of one texel of the directional shadow cascade being drawn; 0 outside directional shadow passes
	// (docs/ideas/grass-shadow-lod.md: thin casters smaller than a texel stochastically, Cook et al. 2007).
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["SHADOW_TEXEL"] = constt(ShaderLanguage::TYPE_FLOAT);
	// True while the vertex function runs a second time for last frame's position (motion vectors).
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["PREVIOUS_FRAME"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_PATH_TRACER"] = constt(ShaderLanguage::TYPE_BOOL);
	// True in render_material()'s bake pass (RenderingServer.scenario_bake_material), where the fragment's BAKE_OUTPUT0..3
	// go to the attachments instead of its albedo, normal, ORM and emission (runtime virtual texture pages).
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_BAKE_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	// True in the path tracer's hit shaders, false in every raster pass: a compile-time constant, so a material can
	// leave raster-only or ray-only code out of the other's shader.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_RAY_TRACING"] = constt(ShaderLanguage::TYPE_BOOL);
	// True in a second build of the shader that the path tracer's camera hits run first (rendering/pathtracing/
	// cheap_camera_hits), a compile-time constant there: leave the costly path out, and where the hit needs it write
	// NEEDS_FULL_HIT = true. That hit is then shaded again, by the whole shader. Always false in raster.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["RAY_CHEAP_HIT"] = constt(ShaderLanguage::TYPE_BOOL);
	// True in passes that keep only depth (shadow maps, a depth pre-pass without normals): a material can skip its colour work.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_DEPTH_ONLY_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	// False when the camera cut-out cannot reach this draw (a constant for the pipeline: its discard compiles out).
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["CAMERA_CUTOUT_REACH"] = constt(ShaderLanguage::TYPE_BOOL);
	// REGION_REACH0..7: false when none of the regions of that gate (RenderingServer.shader_set_region_gate) reaches this
	// draw, a constant for the pipeline: the effect's code compiles out. True where the renderer has no gates.
	for (int i = 0; i < RSE::SHADER_REGION_GATE_MAX; i++) {
		shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins[StringName("REGION_REACH" + itos(i))] = constt(ShaderLanguage::TYPE_BOOL);
	}
	// True in the path tracer's any-hit pass, which reads only the coverage and the light let through.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_ANY_HIT"] = constt(ShaderLanguage::TYPE_BOOL);
	// True at a path traced hit on a captured surface: vertex() already moved it, and the hit keeps the captured position,
	// NORMAL, TANGENT and BINORMAL, so vertex() need only fill the varyings.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_SHAPED_HIT"] = constt(ShaderLanguage::TYPE_BOOL);
	// Stochastic texture filtering (docs/ideas/stochastic-texture-filtering.md): true where a weighted sum of texture
	// reads may be estimated by one read chosen with probability equal to its weight, because something averages the
	// result afterwards (TAA, FSR2 or DLSS in raster; the path tracer's own samples and denoiser). False in shadow
	// passes, bakes, mobile and compatibility.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["STOCHASTIC_FILTERING"] = constt(ShaderLanguage::TYPE_BOOL);
	// True only while the path tracer captures a material's rest variant shapes (render mode rt_vertex_rest_variants):
	// vertex() builds the variant its instance data names, with no wind, contact or view-dependent shaping.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_RT_REST"] = constt(ShaderLanguage::TYPE_BOOL);
	// True only while the path tracer moves the corners of a tetrahedral cage (docs/ideas/tetrahedral-cages.md): points
	// off the mesh, each with the inputs of the mesh vertex nearest to it. vertex() then gives the motion of that part of
	// the mesh and leaves out what belongs to one leaf alone (its own scale or turn about its base).
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_RT_CAGE"] = constt(ShaderLanguage::TYPE_BOOL);
	// Drawn by the cluster page fetch (geometry streaming step 4): the clusters are a paged, coverage-bound cut, so effects
	// that thin the mesh themselves (the plant shader's card reduction) stay off. False wherever no page fetch draws.
	shader_modes[RSE::SHADER_SPATIAL].functions["global"].built_ins["IN_CLUSTER_PAGES"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["constants"].built_ins["PI"] = constvt(ShaderLanguage::TYPE_FLOAT, { pi_scalar });
	shader_modes[RSE::SHADER_SPATIAL].functions["constants"].built_ins["TAU"] = constvt(ShaderLanguage::TYPE_FLOAT, { tau_scalar });
	shader_modes[RSE::SHADER_SPATIAL].functions["constants"].built_ins["E"] = constvt(ShaderLanguage::TYPE_FLOAT, { e_scalar });
	shader_modes[RSE::SHADER_SPATIAL].functions["constants"].built_ins["OUTPUT_IS_SRGB"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["constants"].built_ins["CLIP_SPACE_FAR"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["constants"].built_ins["IS_MULTIVIEW"] = constt(ShaderLanguage::TYPE_BOOL);

	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VERTEX"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["NORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["TANGENT"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["BINORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["POSITION"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["UV"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["UV2"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["POINT_SIZE"] = ShaderLanguage::TYPE_FLOAT;
	// Metres along NORMAL that tessellated displacement raises the surface by (docs/ideas/tessellated-displacement.md).
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["DISPLACEMENT"] = ShaderLanguage::TYPE_FLOAT;
	// Metres between the points DISPLACEMENT is sampled at where the path tracer dices the surface; 0 elsewhere (the
	// mesh's own vertices), so a material can filter its height to the spacing it is sampled at.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["DISPLACEMENT_SPACING"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["Z_CLIP_SCALE"] = ShaderLanguage::TYPE_FLOAT;
	// Written under IN_RT_REST (render mode rt_vertex_rest_variants): the shared rest variant this copy is traced as
	// (negative: none) and the transform, in the copy's own frame, from that variant's blade onto this copy's rest pose.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["RT_REST_VARIANT"] = ShaderLanguage::TYPE_INT;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["RT_REST_TRANSFORM"] = ShaderLanguage::TYPE_MAT4;
	// What a path traced hit needs of vertex() that is one value over the whole copy (a MultiMesh record, or the mesh),
	// packed by the shader. Written, they are stored once a copy, by its vertex 0, with every capture and rest record, in
	// place of the capture's vertex() inputs; at a hit (IN_RAY_TRACING) they hold the values stored.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["RT_KEEP_0"] = ShaderLanguage::TYPE_UVEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["RT_KEEP_1"] = ShaderLanguage::TYPE_UVEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["RT_KEEP_2"] = ShaderLanguage::TYPE_UVEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_ID"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_CUSTOM"] = constt(ShaderLanguage::TYPE_VEC4);
	// The plant (assembly) a vertex belongs to: a mesh part's owner (RenderingServer.mesh_set_parts), else the instance.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["ASSEMBLY_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	// A mesh part's own transform in its owner's space: ASSEMBLY_MATRIX * ASSEMBLY_PART_MATRIX = MODEL_MATRIX. Else
	// identity, but in the path tracer the record's transform on a merged MultiMesh, whose ASSEMBLY_MATRIX is the node's.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["ASSEMBLY_PART_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["ASSEMBLY_CUSTOM"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VERTEX_ID"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["ROUGHNESS"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["BONE_INDICES"] = constt(ShaderLanguage::TYPE_UVEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["BONE_WEIGHTS"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CUSTOM0"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CUSTOM1"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CUSTOM2"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CUSTOM3"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].can_discard = false;

	// Instance state (docs/ideas/gpu-driven-plants.md): what the shader's instance_state() wrote for this MultiMesh record
	// this frame (or, in the previous-frame call, for the previous frame). VALID is false where nothing wrote it: work
	// the values out in vertex() instead.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_0"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_1"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_2"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_3"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_VALID"] = constt(ShaderLanguage::TYPE_BOOL);
	// Last frame's position in one call (docs/ideas/gpu-driven-plants.md, step 3g; Unity URP's Custom motion vectors): when
	// PREVIOUS_VERTEX_WANTED, the motion pass does not run vertex() a second time for last frame. vertex() writes
	// PREVIOUS_VERTEX, where VERTEX was last frame in the same space, worked out with PREV_TIME,
	// INSTANCE_STATE_PREVIOUS_0 to _3 and PREVIOUS_MAIN_CAM_INV_VIEW_MATRIX; last frame's transforms and camera take it
	// to the screen. Only sharing the work that does not change between frames saves anything.
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["PREVIOUS_VERTEX"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["PREVIOUS_VERTEX_WANTED"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["PREVIOUS_MAIN_CAM_INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_PREVIOUS_0"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_PREVIOUS_1"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_PREVIOUS_2"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_PREVIOUS_3"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INSTANCE_STATE_PREVIOUS_VALID"] = constt(ShaderLanguage::TYPE_BOOL);

	// instance_state(): run in compute once per MultiMesh record per frame, before any pass draws it. Writes STATE_0 to
	// STATE_3, which vertex() reads as INSTANCE_STATE_0 to INSTANCE_STATE_3. Per-plant work (a wind sample at the
	// root, maps under the plant) done here instead of once per vertex per pass.
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["INDEX"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["INSTANCE_CUSTOM"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["INSTANCE_COLOR"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["MAIN_CAM_INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["STATE_0"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["STATE_1"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["STATE_2"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["STATE_3"] = ShaderLanguage::TYPE_VEC4;
	// CULL: true leaves the record out of this frame's culled raster draws (it would draw nothing: a blade thinned to
	// zero size). The path tracer is not affected.
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].built_ins["CULL"] = ShaderLanguage::TYPE_BOOL;
	shader_modes[RSE::SHADER_SPATIAL].functions["instance_state"].main_function = true;

	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].main_function = true;

	//builtins
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["MODEL_NORMAL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT3);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["PROJECTION_MATRIX"] = ShaderLanguage::TYPE_MAT4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["INV_PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["MODELVIEW_MATRIX"] = ShaderLanguage::TYPE_MAT4;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["MODELVIEW_NORMAL_MATRIX"] = ShaderLanguage::TYPE_MAT3;
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VIEWPORT_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["MAIN_CAM_INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);

	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["NODE_POSITION_WORLD"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CAMERA_POSITION_WORLD"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CAMERA_DIRECTION_WORLD"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["CAMERA_VISIBLE_LAYERS"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["NODE_POSITION_VIEW"] = constt(ShaderLanguage::TYPE_VEC3);

	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VIEW_INDEX"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VIEW_MONO_LEFT"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["VIEW_RIGHT"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].built_ins["EYE_OFFSET"] = constt(ShaderLanguage::TYPE_VEC3);

	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VERTEX"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["LIGHT_VERTEX"] = ShaderLanguage::TYPE_VEC3;
	// Metres the directional lights' shadow lookups move toward each light (an extra shadow bias for
	// this fragment): a surface that shades its own self-shadowing, such as strand hair with a deep
	// opacity map, skips its own layers in the shadow map.
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["DIRECTIONAL_SHADOW_OFFSET"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["POSITIONAL_SHADOW_OFFSET"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SUN_SHADOW"] = ShaderLanguage::TYPE_FLOAT;
	// The light the ground round this surface reflects onto it (raster, Forward+ and Mobile). rgb: the ground's albedo
	// times the share of the open sky's light that reaches it; a: the share of the surface's hemisphere the ground
	// fills. Zero (the default): none. GROUND_SUN: the share of the sun's light on that ground, 1 by default.
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["GROUND_BOUNCE"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["GROUND_SUN"] = ShaderLanguage::TYPE_FLOAT;
	// The share of the sky's ambient light that reaches this surface past what hides the sky, 1 by default. Unlike AO it
	// leaves global illumination, lightmaps and probes alone: they hold what hides the sky themselves.
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SKY_VISIBILITY"] = ShaderLanguage::TYPE_FLOAT;
	// A uniform random number in [0, 1) for STOCHASTIC_FILTERING's choices, new each pixel and frame (raster) or hit
	// (path tracer). Reuse it for several choices by rescaling (Pharr et al. 2024, eq. 6).
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["STOCHASTIC_RANDOM"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["FRAGCOORD"] = constt(ShaderLanguage::TYPE_VEC4);
	// What a dither goes by: FRAGCOORD.xy, and in a shadow pass the light's own texel, which stays in place when the caster
	// goes between the shadow atlas and a kept layer (FRAGCOORD is the target's pixel there, so its dots would shift).
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["DITHER_COORD"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["FRONT_FACING"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["NORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["TANGENT"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BINORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VIEW"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["NORMAL_MAP"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["NORMAL_MAP_DEPTH"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BENT_NORMAL_MAP"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["STREAMING_UV"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["UV2"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["COLOR"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ALBEDO"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["PREMUL_ALPHA_FACTOR"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ALPHA"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["METALLIC"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SPECULAR"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ROUGHNESS"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RIM"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RIM_TINT"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["CLEARCOAT"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["CLEARCOAT_ROUGHNESS"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SPECULAR_NORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ANISOTROPY"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ANISOTROPY_FLOW"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SSS_STRENGTH"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SSS_TRANSMITTANCE_COLOR"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SSS_TRANSMITTANCE_DEPTH"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SSS_TRANSMITTANCE_BOOST"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BACKLIGHT"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["AO"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["AO_LIGHT_AFFECT"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["EMISSION"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BAKE_OUTPUT0"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BAKE_OUTPUT1"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BAKE_OUTPUT2"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BAKE_OUTPUT3"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["BAKE_OUTPUT4"] = ShaderLanguage::TYPE_FLOAT;
	// A page the material wants for this pixel (a virtual texture's request, 0 none), read back through PageFeedbackRD
	// (Forward+ colour pass only; elsewhere written and dropped).
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["PAGE_FEEDBACK"] = ShaderLanguage::TYPE_UVEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["EMISSION_INDIRECT"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["TRANSMISSION"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["IOR"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ABSORPTION"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SCATTERING"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SCATTERING_ANISOTROPY"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["HAIR"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["HAIR_ABSORPTION"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["HAIR_ROUGHNESS"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["DEPTH"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SCENE_DEPTH"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SCREEN_UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["POINT_COORD"] = constt(ShaderLanguage::TYPE_VEC2);

	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["NODE_POSITION_WORLD"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["CAMERA_POSITION_WORLD"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["CAMERA_DIRECTION_WORLD"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["CAMERA_VISIBLE_LAYERS"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["NODE_POSITION_VIEW"] = constt(ShaderLanguage::TYPE_VEC3);

	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VIEW_INDEX"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VIEW_MONO_LEFT"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VIEW_RIGHT"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["EYE_OFFSET"] = constt(ShaderLanguage::TYPE_VEC3);

	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["MODEL_NORMAL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT3);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["INV_PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["VIEWPORT_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["FOG"] = ShaderLanguage::TYPE_VEC4; // TODO consider adding to light shader
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RADIANCE"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["IRRADIANCE"] = ShaderLanguage::TYPE_VEC4;
	// Six-way lit smoke: the light received from right, top, back / left, bottom, front (six_way_inc.glsl).
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SIX_WAY_RTB"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["SIX_WAY_LBF"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].can_discard = true;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].main_function = true;

	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ALPHA_SCISSOR_THRESHOLD"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ALPHA_HASH_SCALE"] = ShaderLanguage::TYPE_FLOAT;
	// render_mode depth_prepass_alpha: the alpha from which a fragment enters the depth pre-pass (default 0.99).
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["OPAQUE_PREPASS_THRESHOLD"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ALPHA_ANTIALIASING_EDGE"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["ALPHA_TEXTURE_COORDINATE"] = ShaderLanguage::TYPE_VEC2;

	// Path tracer ray that reached this surface. Raster always shades a primary camera ray.
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_IS_PRIMARY"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_IS_SHADOW"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_IS_DIFFUSE"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_IS_SPECULAR"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_IS_SINGULAR"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_BOUNCES"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_DIFFUSE_BOUNCES"] = constt(ShaderLanguage::TYPE_INT);
	// The path tracer ray's cone where it meets the surface (ray cones), in world units: detail finer than this is
	// below the pixel. 0 where unknown and in raster, which has screen derivatives.
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_FOOTPRINT"] = constt(ShaderLanguage::TYPE_FLOAT);
	// The area the path's sample stands for at this surface, in world units across: RAY_FOOTPRINT, widened after a
	// diffuse bounce to the segment's length (a path's area spread, Muller et al. 2021). Detail finer than this
	// averages out in the light the path carries back, so a material may draw its mean there. 0 in raster.
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["RAY_PATH_FOOTPRINT"] = constt(ShaderLanguage::TYPE_FLOAT);
	// Where a RAY_CHEAP_HIT build needs the whole shader (see there).
	shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].built_ins["NEEDS_FULL_HIT"] = ShaderLanguage::TYPE_BOOL;

	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["INV_PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["VIEWPORT_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);

	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["FRAGCOORD"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["NORMAL"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["UV2"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["VIEW"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["SPECULAR_AMOUNT"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["LIGHT"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["LIGHT_COLOR"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["LIGHT_IS_DIRECTIONAL"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["LIGHT_IS_AREA"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["LIGHT_AREA_DIFFUSE_MULTIPLIER"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["LIGHT_AREA_SPECULAR_MULTIPLIER"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["ATTENUATION"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["ALBEDO"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["BACKLIGHT"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["METALLIC"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["ROUGHNESS"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["DIFFUSE_LIGHT"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["SPECULAR_LIGHT"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["ALPHA"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].built_ins["SCREEN_UV"] = constt(ShaderLanguage::TYPE_VEC2);

	shader_modes[RSE::SHADER_SPATIAL].functions["light"].can_discard = true;
	shader_modes[RSE::SHADER_SPATIAL].functions["light"].main_function = true;

	// RT intersection entry point (procedural geometry).
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["ORIGIN"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["WORLD_ORIGIN"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["WORLD_DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["T_MIN"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["T_MAX"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["INV_MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["INV_VIEW_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["INV_PROJECTION_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["VIEWPORT_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["Z_NEAR"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["Z_FAR"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["HIT_UV"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["HIT_NORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["HIT_TANGENT"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["PREV_POSITION"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["AABB_MIN"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].built_ins["AABB_MAX"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].can_discard = false;
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].main_function = true;
	shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].allow_return = true;

	{
		ShaderLanguage::StageFunctionInfo report_func;
		report_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("t_hit", ShaderLanguage::TYPE_FLOAT));
		report_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("kind", ShaderLanguage::TYPE_UINT));
		report_func.return_type = ShaderLanguage::TYPE_VOID;
		shader_modes[RSE::SHADER_SPATIAL].functions["intersection"].stage_functions["report_intersection"] = report_func;
	}

	{
		// The first directional light's visibility at a world position: its shadow maps times its projector
		// (the fork's cloud shadow), for media a shader marches through itself (underwater light). 1 where
		// the point is past the shadow range or the renderer has no shadow maps to read.
		ShaderLanguage::StageFunctionInfo func;
		func.skip_function = "vertex";
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("world_position", ShaderLanguage::TYPE_VEC3));
		func.return_type = ShaderLanguage::TYPE_VEC3;
		shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].stage_functions["sun_visibility"] = func;
		shader_modes[RSE::SHADER_SPATIAL].functions["light"].stage_functions["sun_visibility"] = func;
		// The same for a point that may lie beside or behind the camera: any cascade that covers it answers.
		shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].stage_functions["sun_visibility_off_screen"] = func;
		shader_modes[RSE::SHADER_SPATIAL].functions["light"].stage_functions["sun_visibility_off_screen"] = func;
	}

	{
		// The first directional light's direction (toward the light, world space), for a surface that shadows
		// itself per pixel (SUN_SHADOW). Zero where there is no directional light or the renderer traces its
		// own shadows (the path tracer), so a shader can skip its march there.
		ShaderLanguage::StageFunctionInfo func;
		func.skip_function = "vertex";
		func.return_type = ShaderLanguage::TYPE_VEC3;
		shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].stage_functions["sun_direction"] = func;
		shader_modes[RSE::SHADER_SPATIAL].functions["light"].stage_functions["sun_direction"] = func;
	}

	{
		// The same direction for relief drawn without geometry (parallax occlusion): nonzero under the path tracer
		// too, which has no faces to trace there and applies SUN_SHADOW to the sun's light instead. Zero only
		// without a directional light.
		ShaderLanguage::StageFunctionInfo func;
		func.skip_function = "vertex";
		func.return_type = ShaderLanguage::TYPE_VEC3;
		shader_modes[RSE::SHADER_SPATIAL].functions["fragment"].stage_functions["relief_sun_direction"] = func;
		shader_modes[RSE::SHADER_SPATIAL].functions["light"].stage_functions["relief_sun_direction"] = func;
	}

	{
		// The sun's and the sky's light at a point, for a material that lights itself in vertex() (render mode
		// sun_and_sky_in_vertex): the Mobile renderer. Zero in the others, which keep the light in the fragment stage.
		ShaderLanguage::StageFunctionInfo func;
		func.skip_function = "fragment";
		func.return_type = ShaderLanguage::TYPE_VEC3;
		shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].stage_functions["vertex_sun_direction"] = func;
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("world_position", ShaderLanguage::TYPE_VEC3));
		shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].stage_functions["vertex_sun_light"] = func;
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("normal", ShaderLanguage::TYPE_VEC3));
		shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].stage_functions["vertex_sky_light"] = func;
		func.arguments.write[1].name = "direction";
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("roughness", ShaderLanguage::TYPE_FLOAT));
		shader_modes[RSE::SHADER_SPATIAL].functions["vertex"].stage_functions["vertex_sky_reflection"] = func;
	}

	// spatial render modes
	{
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("blend"), "mix", "add", "sub", "mul", "premul_alpha", "oit" });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("depth_draw"), "opaque", "always", "never" });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("depth_prepass_alpha") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_force_opaque") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("alpha_motion_vectors") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_force_transparent") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("depth_test"), { "default", "disabled", "inverted" } });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("sss_mode_skin") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("hair_cards") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("hair_strands") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_position_raster_only") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("cull"), "back", "front", "disabled" });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("unshaded") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("wireframe") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("diffuse"), "lambert", "lambert_wrap", "burley", "toon" });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("specular"), "schlick_ggx", "toon", "disabled" });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("skip_vertex_transform") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("world_vertex_coords") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("ensure_correct_normals") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("shadows_disabled") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("screen_space_shadows_disabled") }); // no screen-space sun shadows on it (a surface whose depth is a stand-in); the shadow map still applies
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("ambient_light_disabled") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("shadow_to_opacity") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("vertex_lighting") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("particle_trails") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("alpha_to_coverage") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("alpha_to_coverage_and_one") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("debug_shadow_splits") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("fog_disabled") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("specular_occlusion_disabled") });
		// At most one of billboard / billboard_y / billboard_particles (enforced by ShaderLanguage).
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("billboard") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("billboard_y") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("billboard_particles") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("billboard_keep_scale") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("fixed_size") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_vertex"), { "auto", "dynamic", "static", "frozen" } });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_vertex_far_rest") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_vertex_far_rigid") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_vertex_hit_no_inputs") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_vertex_rest_variants") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_opacity_albedo") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_thin_caster") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("thin_shadow_caster") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("half_resolution") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("sun_and_sky_in_vertex") });
		shader_modes[RSE::SHADER_SPATIAL].modes.push_back({ PNAME("rt_blas"), { "auto", "refit", "rebuild" } });
		shader_modes[RSE::SHADER_SPATIAL].stencil_modes.push_back({ PNAME("read") });
		shader_modes[RSE::SHADER_SPATIAL].stencil_modes.push_back({ PNAME("write") });
		shader_modes[RSE::SHADER_SPATIAL].stencil_modes.push_back({ PNAME("write_depth_fail") });
		shader_modes[RSE::SHADER_SPATIAL].stencil_modes.push_back({ PNAME("compare"), { "always", "less", "equal", "less_or_equal", "greater", "not_equal", "greater_or_equal" } });
	}

	/************ CANVAS ITEM **************************/

	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["global"].built_ins["TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["constants"].built_ins["PI"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["constants"].built_ins["TAU"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["constants"].built_ins["E"] = constt(ShaderLanguage::TYPE_FLOAT);

	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["VERTEX"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["UV"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["POINT_SIZE"] = ShaderLanguage::TYPE_FLOAT;

	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["MODEL_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["CANVAS_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["SCREEN_MATRIX"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["INSTANCE_CUSTOM"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["INSTANCE_ID"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["VERTEX_ID"] = constt(ShaderLanguage::TYPE_INT);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["AT_LIGHT_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["TEXTURE_PIXEL_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["CUSTOM0"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].built_ins["CUSTOM1"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].can_discard = false;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["vertex"].main_function = true;

	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["VERTEX"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["SHADOW_VERTEX"] = ShaderLanguage::TYPE_VEC2;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["LIGHT_VERTEX"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["FRAGCOORD"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["NORMAL"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["NORMAL_MAP"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["NORMAL_MAP_DEPTH"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["TEXTURE"] = constt(ShaderLanguage::TYPE_SAMPLER2D);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["TEXTURE_PIXEL_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["NORMAL_TEXTURE"] = constt(ShaderLanguage::TYPE_SAMPLER2D);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["SPECULAR_SHININESS_TEXTURE"] = constt(ShaderLanguage::TYPE_SAMPLER2D);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["SPECULAR_SHININESS"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["SCREEN_UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["REGION_RECT"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["SCREEN_PIXEL_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["POINT_COORD"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].built_ins["AT_LIGHT_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].can_discard = true;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].main_function = true;

	{
		ShaderLanguage::StageFunctionInfo func;
		func.skip_function = "vertex";
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("sdf_pos", ShaderLanguage::TYPE_VEC2));
		func.return_type = ShaderLanguage::TYPE_FLOAT; //whether it could emit
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].stage_functions["texture_sdf"] = func;
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].stage_functions["texture_sdf"] = func;
		func.return_type = ShaderLanguage::TYPE_VEC2; //whether it could emit
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].stage_functions["sdf_to_screen_uv"] = func;
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].stage_functions["sdf_to_screen_uv"] = func;
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].stage_functions["texture_sdf_normal"] = func;
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].stage_functions["texture_sdf_normal"] = func;
	}

	{
		ShaderLanguage::StageFunctionInfo func;
		func.skip_function = "vertex";
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("uv", ShaderLanguage::TYPE_VEC2));
		func.return_type = ShaderLanguage::TYPE_VEC2; //whether it could emit
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["fragment"].stage_functions["screen_uv_to_sdf"] = func;
		shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].stage_functions["screen_uv_to_sdf"] = func;
	}

	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["FRAGCOORD"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["NORMAL"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["COLOR"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["SPECULAR_SHININESS"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT_COLOR"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT_POSITION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT_DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT_ENERGY"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT_IS_DIRECTIONAL"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT_VERTEX"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["LIGHT"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["SHADOW_MODULATE"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["SCREEN_UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["TEXTURE"] = constt(ShaderLanguage::TYPE_SAMPLER2D);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["TEXTURE_PIXEL_SIZE"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].built_ins["POINT_COORD"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].can_discard = true;
	shader_modes[RSE::SHADER_CANVAS_ITEM].functions["light"].main_function = true;

	// canvasitem render modes
	{
		shader_modes[RSE::SHADER_CANVAS_ITEM].modes.push_back({ PNAME("skip_vertex_transform") });
		shader_modes[RSE::SHADER_CANVAS_ITEM].modes.push_back({ PNAME("blend"), "mix", "add", "sub", "mul", "premul_alpha", "disabled" });
		shader_modes[RSE::SHADER_CANVAS_ITEM].modes.push_back({ PNAME("unshaded") });
		shader_modes[RSE::SHADER_CANVAS_ITEM].modes.push_back({ PNAME("light_only") });
		shader_modes[RSE::SHADER_CANVAS_ITEM].modes.push_back({ PNAME("world_vertex_coords") });
	}

	/************ PARTICLES **************************/

	shader_modes[RSE::SHADER_PARTICLES].functions["global"].built_ins["TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["constants"].built_ins["PI"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["constants"].built_ins["TAU"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["constants"].built_ins["E"] = constt(ShaderLanguage::TYPE_FLOAT);

	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["VELOCITY"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["MASS"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["ACTIVE"] = ShaderLanguage::TYPE_BOOL;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["CUSTOM"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["USERDATA1"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["USERDATA2"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["USERDATA3"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["USERDATA4"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["USERDATA5"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["USERDATA6"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["TRANSFORM"] = ShaderLanguage::TYPE_MAT4;
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["LIFETIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["DELTA"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["NUMBER"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["INDEX"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["EMISSION_TRANSFORM"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["EMITTER_VELOCITY"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["INTERPOLATE_TO_END"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["RANDOM_SEED"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["FLAG_EMIT_POSITION"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["FLAG_EMIT_ROT_SCALE"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["FLAG_EMIT_VELOCITY"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["FLAG_EMIT_COLOR"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["FLAG_EMIT_CUSTOM"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["RESTART_POSITION"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["RESTART_ROT_SCALE"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["RESTART_VELOCITY"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["RESTART_COLOR"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["RESTART_CUSTOM"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].built_ins["AMOUNT_RATIO"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["start"].main_function = true;

	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["VELOCITY"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["MASS"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["ACTIVE"] = ShaderLanguage::TYPE_BOOL;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["RESTART"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["CUSTOM"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["USERDATA1"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["USERDATA2"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["USERDATA3"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["USERDATA4"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["USERDATA5"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["USERDATA6"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["TRANSFORM"] = ShaderLanguage::TYPE_MAT4;
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["LIFETIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["DELTA"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["NUMBER"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["INDEX"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["EMISSION_TRANSFORM"] = constt(ShaderLanguage::TYPE_MAT4);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["EMITTER_VELOCITY"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["INTERPOLATE_TO_END"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["RANDOM_SEED"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["FLAG_EMIT_POSITION"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["FLAG_EMIT_ROT_SCALE"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["FLAG_EMIT_VELOCITY"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["FLAG_EMIT_COLOR"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["FLAG_EMIT_CUSTOM"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["COLLIDED"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["COLLISION_NORMAL"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["COLLISION_DEPTH"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["ATTRACTOR_FORCE"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].built_ins["AMOUNT_RATIO"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_PARTICLES].functions["process"].main_function = true;

	{
		ShaderLanguage::StageFunctionInfo emit_vertex_func;
		emit_vertex_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("xform", ShaderLanguage::TYPE_MAT4));
		emit_vertex_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("velocity", ShaderLanguage::TYPE_VEC3));
		emit_vertex_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("color", ShaderLanguage::TYPE_VEC4));
		emit_vertex_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("custom", ShaderLanguage::TYPE_VEC4));
		emit_vertex_func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("flags", ShaderLanguage::TYPE_UINT));
		emit_vertex_func.return_type = ShaderLanguage::TYPE_BOOL; //whether it could emit
		shader_modes[RSE::SHADER_PARTICLES].functions["start"].stage_functions["emit_subparticle"] = emit_vertex_func;
		shader_modes[RSE::SHADER_PARTICLES].functions["process"].stage_functions["emit_subparticle"] = emit_vertex_func;
	}

	// particles render modes
	{
		shader_modes[RSE::SHADER_PARTICLES].modes.push_back({ PNAME("collision_use_scale") });
		shader_modes[RSE::SHADER_PARTICLES].modes.push_back({ PNAME("disable_force") });
		shader_modes[RSE::SHADER_PARTICLES].modes.push_back({ PNAME("disable_velocity") });
		shader_modes[RSE::SHADER_PARTICLES].modes.push_back({ PNAME("keep_data") });
	}

	/************ SKY **************************/

	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["constants"].built_ins["PI"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["constants"].built_ins["TAU"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["constants"].built_ins["E"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["POSITION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["RADIANCE"] = constt(ShaderLanguage::TYPE_SAMPLERCUBE);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["AT_HALF_RES_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["AT_QUARTER_RES_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["AT_CUBEMAP_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["REPROJECTION_FRAME"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["REPROJECTION_BLOCK"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["REPROJECTION_BLOCK_HEIGHT"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["REPROJECTION_PERIOD"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["REPROJECTION_SEGMENT"] = constt(ShaderLanguage::TYPE_UINT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["REPROJECTION_SEGMENTS"] = constt(ShaderLanguage::TYPE_UINT);
	// The far panorama (rendering/environment/sky/far_panorama): true in the pass that draws it (a half resolution
	// pass, AT_HALF_RES_PASS also true, toward directions round the horizon from where the camera was); where the one
	// the passes read was drawn from (w 1 if there is one).
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["AT_PANORAMA_PASS"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["PANORAMA_ORIGIN"] = constt(ShaderLanguage::TYPE_VEC4);
	{
		// far_panorama(dir): its premultiplied colour and transmittance toward dir as drawn from PANORAMA_ORIGIN (alpha
		// -1 where it holds nothing); far_panorama_depth(dir): the distance it drew there from PANORAMA_ORIGIN (-1 none).
		ShaderLanguage::StageFunctionInfo func;
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("direction", ShaderLanguage::TYPE_VEC3));
		func.return_type = ShaderLanguage::TYPE_VEC4;
		shader_modes[RSE::SHADER_SKY].functions["sky"].stage_functions["far_panorama"] = func;
		func.return_type = ShaderLanguage::TYPE_FLOAT;
		shader_modes[RSE::SHADER_SKY].functions["sky"].stage_functions["far_panorama_depth"] = func;
	}
	// The quarter resolution pass as a table of directions (rendering/environment/sky/mobile/quarter_res_table): its size in
	// texels, 0 in a pass that has none. The pass then draws the direction the shader chose for each texel.
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["QUARTER_RES_TABLE"] = constt(ShaderLanguage::TYPE_VEC2);
	{
		// quarter_res_table(uv): what the shader's quarter resolution pass wrote there, filtered, repeating across.
		ShaderLanguage::StageFunctionInfo func;
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("uv", ShaderLanguage::TYPE_VEC2));
		func.return_type = ShaderLanguage::TYPE_VEC4;
		shader_modes[RSE::SHADER_SKY].functions["sky"].stage_functions["quarter_res_table"] = func;
	}
	{
		// Early ray termination across the segments of a segmented march (docs/ideas/async-sky.md): publishes this
		// segment's own running transmittance and returns the product of the running transmittances of the segments
		// in front of it (an upper bound of their final one), so a segment hidden behind them can stop. 1 in raster.
		ShaderLanguage::StageFunctionInfo func;
		func.arguments.push_back(ShaderLanguage::StageFunctionInfo::Argument("segment_transmittance", ShaderLanguage::TYPE_FLOAT));
		func.return_type = ShaderLanguage::TYPE_FLOAT;
		shader_modes[RSE::SHADER_SKY].functions["sky"].stage_functions["segment_front_transmittance"] = func;
	}
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT0_ENABLED"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT0_DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT0_ENERGY"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT0_COLOR"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT0_SIZE"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT1_ENABLED"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT1_DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT1_ENERGY"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT1_COLOR"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT1_SIZE"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT2_ENABLED"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT2_DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT2_ENERGY"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT2_COLOR"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT2_SIZE"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT3_ENABLED"] = constt(ShaderLanguage::TYPE_BOOL);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT3_DIRECTION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT3_ENERGY"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT3_COLOR"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["global"].built_ins["LIGHT3_SIZE"] = constt(ShaderLanguage::TYPE_FLOAT);

	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["COLOR"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["ALPHA"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["EYEDIR"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["SCREEN_UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["FRAGCOORD"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["SKY_COORDS"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["HALF_RES_COLOR"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["QUARTER_RES_COLOR"] = constt(ShaderLanguage::TYPE_VEC4);
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["FOG"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_SKY].functions["sky"].built_ins["REPROJECTION_DEPTH"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_SKY].functions["sky"].main_function = true;

	// sky render modes
	{
		shader_modes[RSE::SHADER_SKY].modes.push_back({ PNAME("use_half_res_pass") });
		shader_modes[RSE::SHADER_SKY].modes.push_back({ PNAME("half_res_reprojection") });
		shader_modes[RSE::SHADER_SKY].modes.push_back({ PNAME("use_quarter_res_pass") });
		shader_modes[RSE::SHADER_SKY].modes.push_back({ PNAME("disable_fog") });
		shader_modes[RSE::SHADER_SKY].modes.push_back({ PNAME("use_debanding") });
	}

	/************ FOG **************************/

	shader_modes[RSE::SHADER_FOG].functions["global"].built_ins["TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_FOG].functions["constants"].built_ins["PI"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_FOG].functions["constants"].built_ins["TAU"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_FOG].functions["constants"].built_ins["E"] = constt(ShaderLanguage::TYPE_FLOAT);

	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["WORLD_POSITION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["OBJECT_POSITION"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["UVW"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["SIZE"] = constt(ShaderLanguage::TYPE_VEC3);
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["SDF"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["ALBEDO"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["DENSITY"] = ShaderLanguage::TYPE_FLOAT;
	shader_modes[RSE::SHADER_FOG].functions["fog"].built_ins["EMISSION"] = ShaderLanguage::TYPE_VEC3;
	shader_modes[RSE::SHADER_FOG].functions["fog"].main_function = true;

	/************ TEXTURE_BLIT **************************/

	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["global"].built_ins["TIME"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["constants"].built_ins["PI"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["constants"].built_ins["TAU"] = constt(ShaderLanguage::TYPE_FLOAT);
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["constants"].built_ins["E"] = constt(ShaderLanguage::TYPE_FLOAT);

	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["FRAGCOORD"] = constt(ShaderLanguage::TYPE_VEC4);

	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["UV"] = constt(ShaderLanguage::TYPE_VEC2);
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["MODULATE"] = constt(ShaderLanguage::TYPE_VEC4);

	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["COLOR0"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["COLOR1"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["COLOR2"] = ShaderLanguage::TYPE_VEC4;
	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].built_ins["COLOR3"] = ShaderLanguage::TYPE_VEC4;

	shader_modes[RSE::SHADER_TEXTURE_BLIT].functions["blit"].main_function = true;

	// Texture Blit Modes
	{
		shader_modes[RSE::SHADER_TEXTURE_BLIT].modes.push_back({ PNAME("blend"), "mix", "add", "sub", "mul", "disabled" });
	}

	// Must be kept in sync with the Shader::Mode enum.
	shader_types_list.push_back("spatial");
	shader_types_list.push_back("canvas_item");
	shader_types_list.push_back("particles");
	shader_types_list.push_back("sky");
	shader_types_list.push_back("fog");
	shader_types_list.push_back("texture_blit");
	DEV_ASSERT(shader_types_list.size() == Shader::MODE_MAX);

	for (const String &type : shader_types_list) {
		shader_types.insert(type);
	}
}
