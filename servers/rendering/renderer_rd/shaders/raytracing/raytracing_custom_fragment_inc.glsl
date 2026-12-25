// Custom shader fragment setup for RT hit groups (closest-hit and any-hit).
// Include inside main() under #ifdef RT_CUSTOM_HIT_GROUP.
//
// Required variables before inclusion:
//   uint  rt_geometry_idx   -- geometry/material index
//   vec3  rt_hit_pos        -- world-space hit position
//   vec2  rt_uv             -- interpolated UV
//   vec2  rt_uv2            -- interpolated UV2
//   vec3  rt_normal         -- world-space geometry normal (flipped like raster DO_SIDE_CHECK)
//   vec3  rt_tangent        -- world-space tangent
//   vec3  rt_bitangent      -- world-space bitangent
//   bool  rt_front_face     -- FRONT_FACING equivalent
//
// Required bindings/types:
//   rt_entry_material(), CustomMaterialUniforms, scene_data_block

rt_mat = rt_entry_material(rt_geometry_idx);
material = CustomMaterialUniforms(rt_mat.uniform_address);

// Matrices.
mat4 rt_view_matrix = transpose(mat4(scene_data_block.data.view_matrix[0],
		scene_data_block.data.view_matrix[1],
		scene_data_block.data.view_matrix[2],
		vec4(0.0, 0.0, 0.0, 1.0)));

GeometryData rt_geom = geometries[rt_geometry_idx];
rt_resolve_streamed(rt_geom, uint(RT_HIT_PRIMITIVE_ID));
uint rt_instance_record = instance_record(rt_geom, uint(RT_HIT_PRIMITIVE_ID));
if ((rt_geom.flags & FLAG_CAGE_RECORD) != 0u) {
	uint64_t rt_cage_base = uint64_t(rt_cage_records.y) << 32ul | uint64_t(rt_cage_records.x);
	uint rt_cage_row = uint(RT_INSTANCE_ID) - rt_cage_records.z;
	Uint32Buffer rt_cage_table = Uint32Buffer(rt_cage_base + uint64_t(rt_cage_row) * 4ul);
	rt_instance_record = rt_cage_table.v[0];
	// Tet entries shared across MultiMeshes hold no record address: the copy's MultiMesh comes from its source slot,
	// whose address follows the per-record sources. Only the cage pass writes those slots, and every such entry's layout
	// names a colour or INSTANCE_CUSTOM. An entry of the MultiMesh record pass has no address when its MultiMesh has
	// neither: its slot was never written, and the address read through it lay up to 32 GB past the table.
	bool rt_cage_fields = (rt_geom.instance_data_layout & 0xFFFF00u) != 0xFFFF00u;
	if (rt_geom.instance_data_address == 0ul && rt_cage_fields && rt_cage_records.w != 0u) {
		uint rt_cage_source = Uint32Buffer(rt_cage_base + (uint64_t(rt_cage_records.w) + uint64_t(rt_cage_row)) * 4ul).v[0];
		Uint32Buffer rt_cage_address = Uint32Buffer(rt_cage_base + (uint64_t(rt_cage_records.w) * 2ul + uint64_t(rt_cage_source) * 2ul) * 4ul);
		rt_geom.instance_data_address = uint64_t(rt_cage_address.v[1]) << 32ul | uint64_t(rt_cage_address.v[0]);
	}
}
// A rested grass copy: its variant's entry is shared by every tile, so the copy's own record and RT_REST_TRANSFORM come
// from its tile's slot. vertex() then runs on that record at rest (IN_RT_REST), with MODEL_MATRIX = node x record as
// raster has it: the traced instance is node x record x RT_REST_TRANSFORM.
mat4 rt_rest_shape_inverse = mat4(1.0);
#ifdef RT_KEEP_USED
// The values this copy keeps (RT_KEEP_0 to 2): in its capture's second block, or in its tile's rest records.
uint64_t rt_keep_address = 0ul;
if ((rt_geom.flags & (FLAG_CAPTURED | FLAG_REST)) == (FLAG_CAPTURED | FLAG_REST)) {
	uint rt_keep_copy = instance_record(rt_geom, uint(RT_HIT_PRIMITIVE_ID));
	rt_keep_address = rt_geom.vertex_address + uint64_t(rt_geom.rest_byte_offset) + uint64_t(rt_keep_copy) * 48ul;
}
#endif
#ifdef RT_REST_VARIANTS
if ((rt_geom.flags & FLAG_REST_VARIANT) != 0u) {
	// The row's record names its tile's slot; its place among the tile's rows (from the slot's first record) indexes
	// the tile's live list, which holds the copy. A patch's hit has both already (rt_rest_patch_resolve()).
	uint rt_rest_slot = rt_rest_patch_slot;
	uint rt_rest_row = 0u;
	if (!rt_rest_patch_hit) {
		rt_rest_row = uint(RT_INSTANCE_ID) - rt_cage_records.z;
		rt_rest_slot = Uint32Buffer((uint64_t(rt_cage_records.y) << 32ul | uint64_t(rt_cage_records.x)) + uint64_t(rt_rest_row) * 4ul).v[0];
	}
	Uint32Buffer rt_rest_tile = Uint32Buffer((uint64_t(rt_rest_tiles.y) << 32ul | uint64_t(rt_rest_tiles.x)) + uint64_t(rt_rest_slot) * 32ul);
	uint rt_rest_blade = rt_rest_patch_hit ? rt_rest_patch_blade : rt_rest_row - rt_rest_tile.v[5];
	rt_geom.instance_data_address = uint64_t(rt_rest_tile.v[1]) << 32ul | uint64_t(rt_rest_tile.v[0]);
	rt_geom.instance_data_layout = rt_rest_tile.v[2];
	uint64_t rt_rest_records = uint64_t(rt_rest_tile.v[4]) << 32ul | uint64_t(rt_rest_tile.v[3]);
	Uint32Buffer rt_rest_live = Uint32Buffer(rt_rest_records + (uint64_t(rt_rest_tile.v[6]) + uint64_t(rt_rest_blade)) * 4ul);
	rt_instance_record = rt_rest_live.v[0];
	Uint32Buffer rt_rest_shape = Uint32Buffer(rt_rest_records + uint64_t(rt_instance_record) * 64ul);
	mat4 rt_shape = transpose(mat4(uintBitsToFloat(uvec4(rt_rest_shape.v[0], rt_rest_shape.v[1], rt_rest_shape.v[2], rt_rest_shape.v[3])),
			uintBitsToFloat(uvec4(rt_rest_shape.v[4], rt_rest_shape.v[5], rt_rest_shape.v[6], rt_rest_shape.v[7])),
			uintBitsToFloat(uvec4(rt_rest_shape.v[8], rt_rest_shape.v[9], rt_rest_shape.v[10], rt_rest_shape.v[11])), vec4(0.0, 0.0, 0.0, 1.0)));
	rt_rest_shape_inverse = inverse(rt_shape);
#ifdef RT_KEEP_USED
	// After the records (16 words a copy) and the live list (one).
	rt_keep_address = rt_rest_records + (uint64_t(rt_rest_tile.v[6] / 16u) * 17ul + uint64_t(rt_instance_record) * 12ul) * 4ul;
#endif
	rt_geom.flags &= ~FLAG_INSTANCE_XFORM;
	rt_in_rest = true;
}
#endif
#ifdef RT_KEEP_USED
if (rt_keep_address != 0ul) {
	Uint32Buffer rt_kept = Uint32Buffer(rt_keep_address);
	rt_keep_0 = uvec4(rt_kept.v[0], rt_kept.v[1], rt_kept.v[2], rt_kept.v[3]);
	rt_keep_1 = uvec4(rt_kept.v[4], rt_kept.v[5], rt_kept.v[6], rt_kept.v[7]);
	rt_keep_2 = uvec4(rt_kept.v[8], rt_kept.v[9], rt_kept.v[10], rt_kept.v[11]);
} else if (!rt_in_any_hit && (rt_geom.flags & FLAG_CAPTURED) == 0u) {
	// A plant on its tetrahedral cage, or a mesh part that sways with it: what vertex() kept at the cage's corners, next to
	// the plant's motion (plant_poses.glsl). Its entry names the pose as -2 - pose, or, for a tet, the cage record table.
	int rt_keep_pose = -2 - motion_indices[rt_geometry_idx];
	uint rt_pose_row = uint(RT_INSTANCE_ID) - rt_cage_records.z;
	if (rt_keep_pose < 0 && rt_rest_tiles.z != 0u && uint(RT_INSTANCE_ID) >= rt_cage_records.z) {
		uint64_t rt_pose_table = uint64_t(rt_cage_records.y) << 32ul | uint64_t(rt_cage_records.x);
		rt_keep_pose = int(Uint32Buffer(rt_pose_table + (uint64_t(rt_rest_tiles.z) + uint64_t(rt_pose_row)) * 4ul).v[0]) - 1;
	}
	if (rt_keep_pose >= 0) {
		InstanceMotionData rt_kept_pose = motion_transforms[motion_transforms.length() - 2 - 2 * rt_keep_pose];
		rt_keep_0 = floatBitsToUint(vec4(rt_kept_pose.prev_xform[0], rt_kept_pose.prev_xform[1], rt_kept_pose.prev_xform[2], rt_kept_pose.prev_xform[3]));
		rt_keep_1 = floatBitsToUint(vec4(rt_kept_pose.prev_xform[4], rt_kept_pose.prev_xform[5], rt_kept_pose.prev_xform[6], rt_kept_pose.prev_xform[7]));
		rt_keep_2 = floatBitsToUint(vec4(rt_kept_pose.prev_xform[8], rt_kept_pose.prev_xform[9], rt_kept_pose.prev_xform[10], rt_kept_pose.prev_xform[11]));
	}
}
#endif
// ASSEMBLY_CUSTOM as raster gives it: a mesh part's owner record's (FLAG_ASSEMBLY), else the MultiMesh record's own.
// A part's colour and INSTANCE_CUSTOM are its part record's.
GeometryData rt_geom_owner = rt_geom;
uint rt_owner_record = rt_instance_record;
float rt_part_scale = 1.0;
mat4 rt_assembly_owner = mat4(1.0); // The owner record when the copy holds it (assembly_owner_transform()).
if ((rt_geom.flags & FLAG_ASSEMBLY) != 0u) {
	GeometryData rt_geom_part;
	uint rt_part_record;
	rt_part_scale = assembly_part_scale(rt_geom);
	assembly_records(rt_geom, rt_instance_record, rt_geom_part, rt_part_record, rt_geom_owner, rt_owner_record);
	rt_assembly_owner = assembly_owner_transform(rt_geom, rt_geom_owner, rt_owner_record);
	rt_geom.instance_data_address = rt_geom_part.instance_data_address;
	rt_geom.instance_data_layout = rt_geom_part.instance_data_layout;
	rt_instance_record = rt_part_record;
}
#ifdef RT_USES_INSTANCE_CUSTOM
instance_custom = fetch_instance_custom(rt_geom, rt_instance_record);
assembly_custom = (rt_geom.flags & FLAG_SINGLE_OWNER) != 0u ? vec4(0.0) : fetch_instance_custom(rt_geom_owner, rt_owner_record);
#endif
read_model_matrix = mat4(RT_OBJECT_TO_WORLD) * rt_rest_shape_inverse;
// Matches the rasterizer's uniform-scale case; instance scale flags that would
// select the inverse-transpose form are not available to hit shaders.
model_normal_matrix = mat3(read_model_matrix);
read_view_matrix = rt_view_matrix;
inv_view_matrix = transpose(mat4(scene_data_block.data.inv_view_matrix[0],
		scene_data_block.data.inv_view_matrix[1],
		scene_data_block.data.inv_view_matrix[2],
		vec4(0.0, 0.0, 0.0, 1.0)));
// The trace runs in world minus rt_origin; user code gets the absolute matrices it expects
// (view_abs = view_rel * translate(-rt_origin)). Their product, MODELVIEW, is unchanged.
read_model_matrix[3].xyz += rt_origin.xyz;
assembly_matrix = read_model_matrix * rt_assembly_owner;
inv_view_matrix[3].xyz += rt_origin.xyz;
read_view_matrix[3].xyz -= mat3(read_view_matrix) * rt_origin.xyz;
projection_matrix = scene_data_block.data.projection_matrix;
inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
read_viewport_size = scene_data_block.data.viewport_size;
global_time = scene_data_block.data.time;

mat4 rt_world_to_object = mat4(RT_WORLD_TO_OBJECT);

vertex = (rt_world_to_object * vec4(rt_hit_pos, 1.0)).xyz;
// Unflipped normal for vertex code, as in raster.
normal = mat3(rt_world_to_object) * (rt_front_face ? rt_normal : -rt_normal);
tangent = mat3(rt_world_to_object) * rt_tangent;
binormal = mat3(rt_world_to_object) * rt_bitangent;
uv_interp = rt_uv;
uv2_interp = rt_uv2;
#if defined(RT_USES_CUSTOM_ATTRIBS) && defined(RT_HIT_ATTRIBS_DECLARED)
// CUSTOM0-3 for vertex() (raster reads them per vertex; here they are interpolated at the hit).
{
#ifdef RT_STAGE_CLOSEST_HIT
	uint rt_ci0 = rt_hit_indices.x;
	uint rt_ci1 = rt_hit_indices.y;
	uint rt_ci2 = rt_hit_indices.z;
#else
	uint rt_ci0, rt_ci1, rt_ci2;
	get_triangle_indices(rt_geom, rt_ci0, rt_ci1, rt_ci2);
#endif
	vec3 rt_cbary = vec3(1.0 - attribs.x - attribs.y, attribs.x, attribs.y);
	custom0_attrib = fetch_custom_attrib(rt_geom, 0u, rt_ci0, rt_ci1, rt_ci2, rt_cbary);
	custom1_attrib = fetch_custom_attrib(rt_geom, 1u, rt_ci0, rt_ci1, rt_ci2, rt_cbary);
	custom2_attrib = fetch_custom_attrib(rt_geom, 2u, rt_ci0, rt_ci1, rt_ci2, rt_cbary);
	custom3_attrib = fetch_custom_attrib(rt_geom, 3u, rt_ci0, rt_ci1, rt_ci2, rt_cbary);
}
#endif
color_interp = rt_color * fetch_instance_color(rt_geom, rt_instance_record);
// VIEW is view-space in the rasterizer; rotate the incoming ray to match.
view = -normalize(mat3(rt_view_matrix) * RT_WORLD_RAY_DIRECTION);
rt_front_facing = rt_front_face;
rt_screen_uv = vec2(RT_LAUNCH_ID.xy) / vec2(RT_LAUNCH_SIZE.xy);
rt_frag_coord = vec4(RT_LAUNCH_ID.xy, 0.0, 1.0);
// IN_SHADOW_PASS: true for every ray but the camera's.
rt_in_shadow_pass = !rt_ray_is_primary(payload.packed_bounces_flags); // a shadow ray or past a bounce (constant in bounce hit groups)
// STOCHASTIC_RANDOM: a number of its own for the texture choices, from the path's random state, which is left as it
// was so the path's own samples do not change with the setting. It must be independent of the hit's other random
// decisions (Pharr et al., "Filtering After Shading With Stochastic Texture Filtering", I3D 2024: the choice is one
// more dimension of the integral). The plain PCG output of the state is the first number rand() draws next, the
// light, sky or BSDF lobe choice of this very hit: a texel chosen with the same number as the light correlates the two
// and the estimate converges to a darker or lighter ground than the filtered one. So the state takes a stream
// constant first (the first SHA-256 word) and two PCG rounds (Jarzynski and Olano, JCGT 9(3) 2020).
{
	uint rt_sr = pcg_hash(pcg_hash(payload.rng_state ^ 0x6a09e667u));
	rt_stochastic_random = float(rt_sr >> 8u) * (1.0 / 16777216.0);
}

// Both relative to rt_origin, so the product stays precise far from the world origin.
mat4 rt_default_modelview_matrix = rt_view_matrix * mat4(RT_OBJECT_TO_WORLD);
rt_modelview_matrix = rt_default_modelview_matrix;
rt_modelview_normal_matrix = mat3(rt_modelview_matrix);

// A merged MultiMesh: the BLAS holds every instance baked into the node's space, while raster runs vertex() on the
// mesh with MODEL_MATRIX = node x instance. Give vertex() the same: the hit in the instance's own space, and the
// instance's transform folded into the model matrices.
mat4 rt_ixf = mat4(1.0);
mat3 rt_ixf_inv3 = mat3(1.0);
// The traced frame in the node's space: a capture restores it as it is after vertex() (only an orthogonal instance
// transform would bring it back exactly through the instance's space).
mat3 rt_node_modelview_normal_matrix = rt_modelview_normal_matrix;
vec3 rt_node_normal = normal;
vec3 rt_node_tangent = tangent;
vec3 rt_node_binormal = binormal;
mat4 rt_node_model_matrix = read_model_matrix;
mat3 rt_node_model_normal_matrix = model_normal_matrix;
if ((rt_geom.flags & FLAG_INSTANCE_XFORM) != 0u) {
	// A part's copy: its part record (in the owner record when the copy holds that too); else the copy's record.
	rt_ixf = (rt_geom.flags & FLAG_ASSEMBLY) != 0u ? fetch_record_transform(rt_geom, rt_instance_record) : fetch_instance_transform(rt_geom, uint(RT_HIT_PRIMITIVE_ID));
	// A thinned part record grows about its origin, as raster's part rows do (assembly_part_rows()).
	rt_ixf[0].xyz *= rt_part_scale;
	rt_ixf[1].xyz *= rt_part_scale;
	rt_ixf[2].xyz *= rt_part_scale;
	if ((rt_geom.flags & (FLAG_ASSEMBLY | FLAG_SINGLE_OWNER)) != 0u) {
		assembly_part_matrix = rt_ixf;
	} else {
		assembly_matrix = read_model_matrix * rt_ixf; // A copy that is no part: its own, as in raster.
	}
	rt_ixf = rt_assembly_owner * rt_ixf;
	if (determinant(mat3(rt_ixf)) == 0.0) {
		rt_ixf = mat4(1.0); // A copy scaled flat has no way back: vertex() runs in the node's space.
	}
	rt_ixf_inv3 = inverse(mat3(rt_ixf));
	vertex = rt_ixf_inv3 * (vertex - rt_ixf[3].xyz);
	// Normals by the inverse transpose of the instance's 3x3 (its own normal matrix), inverted.
	normal = normalize(transpose(mat3(rt_ixf)) * normal);
	tangent = normalize(rt_ixf_inv3 * tangent);
	binormal = normalize(rt_ixf_inv3 * binormal);
	read_model_matrix = read_model_matrix * rt_ixf;
	model_normal_matrix = mat3(read_model_matrix);
	rt_default_modelview_matrix = rt_default_modelview_matrix * rt_ixf;
	rt_modelview_matrix = rt_default_modelview_matrix;
	rt_modelview_normal_matrix = mat3(rt_modelview_matrix);
}

if ((rt_geom.flags & FLAG_REST_VARIANT) != 0u) {
	rt_modelview_matrix = rt_default_modelview_matrix * rt_rest_shape_inverse;
	rt_modelview_normal_matrix = mat3(rt_modelview_matrix);
}

// Captured geometry already went through vertex(); re-running it must only produce the varyings.
bool rt_captured = (rt_geom.flags & FLAG_CAPTURED) != 0u;
rt_shaped_hit = rt_captured && (rt_geom.flags & FLAG_REST_VARIANT) == 0u;
// A rested grass copy whose variant kept its vertex() inputs: the shading frame is vertex()'s own, run on the copy's
// record at rest, as raster's rest pose has it (with its distance softening of the normal). The variant's frame mapped
// through RT_REST_TRANSFORM would not be: that map is not orthogonal (width, view-facing shear), and the variant was
// captured from canonical instance data, not this copy's.
bool rt_rest_frame = false;
vec3 rt_captured_vertex = vertex;
#ifdef RT_HIT_ATTRIBS_DECLARED
// The hit point is already displaced: give vertex() the rest pose raster gives it, when the capture kept it
// (shaders whose varyings, UV, UV2 or COLOR outlive vertex()). Otherwise vertex() sees the displaced point.
#ifdef RT_KEEP_USED
// No inputs were kept: vertex() has the values above instead.
#if defined(RT_REST_VARIANTS) && !(defined(RT_HIT_WORK) && RT_HIT_WORK == 4)
rt_rest_frame = rt_captured && (rt_geom.flags & FLAG_REST_VARIANT) != 0u;
#endif
#else
if (rt_captured) {
	vec3 rt_rest_vertex;
	TBNResult rt_rest_tbn;
	if (fetch_rest_attributes(rt_geom, attribs, rt_rest_vertex, rt_rest_tbn)) {
		vertex = rt_rest_vertex;
		normal = rt_rest_tbn.normal;
		tangent = rt_rest_tbn.tangent;
		binormal = rt_rest_tbn.binormal;
		if ((rt_geom.flags & FLAG_INSTANCE_XFORM) != 0u) {
			// The rest block is in the capture's space, as the positions: a merged MultiMesh's node space, with the
			// instance's transform applied. vertex() takes its inputs in the instance's own space (the transform is in
			// MODEL_MATRIX above), as raster gives them: take it back out, as for the hit point.
			vertex = rt_ixf_inv3 * (vertex - rt_ixf[3].xyz);
			normal = normalize(transpose(mat3(rt_ixf)) * normal);
			tangent = normalize(rt_ixf_inv3 * tangent);
			binormal = normalize(rt_ixf_inv3 * binormal);
		}
#if defined(RT_REST_VARIANTS) && !(defined(RT_HIT_WORK) && RT_HIT_WORK == 4)
		// Compiled in only where it can be true: it hands vertex()'s normal on, which keeps the whole of a vertex() in
		// every hit shader that has it (BERLENGA_PT_HIT_WORK 4 times a hit without the material).
		rt_rest_frame = (rt_geom.flags & FLAG_REST_VARIANT) != 0u;
#endif
	}
}
#endif // RT_KEEP_USED
#endif

// Run vertex shader (computes varyings, may modify built-ins).
/* RT_CUSTOM_VERTEX_CALL */

// fragment() has the node's own MODEL_MATRIX, as in raster: only vertex() sees a merged copy's.
read_model_matrix = rt_node_model_matrix;
model_normal_matrix = rt_node_model_normal_matrix;

if (rt_captured) {
	vertex = rt_captured_vertex;
	if (!rt_rest_frame) {
		normal = rt_node_normal;
		tangent = rt_node_tangent;
		binormal = rt_node_binormal;
		rt_modelview_normal_matrix = rt_node_modelview_normal_matrix;
	}
	// The position stays the traced one, in the variant's space; the rest frame keeps vertex()'s normal matrix (node x
	// record, as raster).
	rt_modelview_matrix = rt_default_modelview_matrix;
}

// Post-vertex transform: object-space -> view-space (mirrors rasterizer post-vertex,
// honoring MODELVIEW_MATRIX overrides from the vertex code).
vertex = (rt_modelview_matrix * vec4(vertex, 1.0)).xyz;
normal = normalize(rt_modelview_normal_matrix * normal);
// Flipped on back faces, as in raster.
if (!rt_front_face) {
	normal = -normal;
}
// A rested copy's geometric normal for the path's own tests (sides, offsets, the diffuse and backlit halves, wetness),
// as a capture gives it: vertex()'s normal at rest, with its distance softening towards the ground. The variant's
// stored normal is the canonical blade's, unsoftened, mapped by RT_REST_TRANSFORM from canonical instance data.
vec3 rt_rest_geometry_normal = vec3(0.0);
if (rt_rest_frame) {
	rt_rest_geometry_normal = rt_side_checked_normal(rt_geom, normalize(mat3(inv_view_matrix) * (rt_front_face ? normal : -normal)), rt_front_face);
}
tangent = normalize(rt_modelview_normal_matrix * tangent);
binormal = normalize(rt_modelview_normal_matrix * binormal);

#ifdef RT_USES_SCENE_DEPTH
rt_scene_depth = payload_peel_scene_depth(payload);
#endif

// Fragment outputs are globals, reset per invocation.
light_vertex = vertex;

// A call so that `discard` (rewritten to `return`) only exits the fragment code.
rt_run_fragment_shader();

#ifdef RT_STAGE_CLOSEST_HIT
// The cheap build of the material cannot shade this hit: the raygen traces it again with the whole shader. Nothing has
// been written yet but the guides the whole shader writes again, and the payload is as it came but for hit_t.
if (RT_CHEAP_HIT_GROUP && needs_full_hit) {
	payload.hit_t = -FULL_HIT_SCALE * gl_HitTEXT;
	return;
}
#endif

#if defined(PAGE_FEEDBACK_USED) && defined(RT_STAGE_CLOSEST_HIT)
// Page feedback, as the raster colour pass writes it (scene_forward_clustered.glsl): one pixel of each 8 x 8 cell, a
// different one each frame, stores the page its camera ray wanted. The path tracer draws no colour pass, so without
// this a virtual texture knows nothing of what the view shows. A mirror's or water's hit asks too, where the pixel's
// path has not asked yet: its ground is as sharp in the picture as ground seen directly, often behind the camera.
// Diffuse bounces ask for nothing: they read whatever coarser page is resident.
if ((rt_ray_is_primary(payload.packed_bounces_flags) || rt_ray_is_specular(payload.packed_bounces_flags)) && is_sample_zero(payload.packed_bounces_flags) && page_feedback != uvec2(0u)) {
	const uvec2 rt_fb_px = RT_LAUNCH_ID.xy;
	const uint rt_fb_pick = (uint(get_rt_param(RT_PARAM_FRAME_INDEX)) * 37u) & 63u;
	if (((rt_fb_px.x & 7u) | ((rt_fb_px.y & 7u) << 3u)) == rt_fb_pick) {
		const uint rt_fb_i = (rt_fb_px.y >> 3u) * ((RT_LAUNCH_SIZE.x + 7u) >> 3u) + (rt_fb_px.x >> 3u);
		if (rt_fb_i < RT_PAGE_FEEDBACK_CELLS && (rt_ray_is_primary(payload.packed_bounces_flags) || rt_page_feedback.data[rt_fb_i] == uvec2(0u))) {
			rt_page_feedback.data[rt_fb_i] = page_feedback;
		}
	}
}
#endif
