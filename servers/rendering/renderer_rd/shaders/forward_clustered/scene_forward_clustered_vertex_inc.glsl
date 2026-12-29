// The vertex stage of the Forward+ scene shader, behind macros (VS_IN, VS_OUT, VS_POSITION, ...) that
// scene_forward_clustered.glsl defines per stage, so the visibility resolve can also run it inside a fragment
// (docs/ideas/visibility-buffer.md, phase 2). Forward draws expand the macros to the plain vertex stage. Declarations:
// scene_forward_clustered_vertex_decls_inc.glsl, included first.

#ifdef USE_DOUBLE_PRECISION
// Helper functions for emulating double precision when adding floats.
vec3 quick_two_sum(vec3 a, vec3 b, out vec3 out_p) {
	vec3 s = a + b;
	out_p = b - (s - a);
	return s;
}

vec3 two_sum(vec3 a, vec3 b, out vec3 out_p) {
	vec3 s = a + b;
	vec3 v = s - a;
	out_p = (a - (s - v)) + (b - v);
	return s;
}

vec3 double_add_vec3(vec3 base_a, vec3 prec_a, vec3 base_b, vec3 prec_b, out vec3 out_precision) {
	vec3 s, t, se, te;
	s = two_sum(base_a, base_b, se);
	t = two_sum(prec_a, prec_b, te);
	se += t;
	s = quick_two_sum(s, se, se);
	se += te;
	s = quick_two_sum(s, se, out_precision);
	return s;
}
#endif

uint multimesh_stride() {
	uint stride = sc_multimesh_format_2d() ? 2 : 3;
	stride += sc_multimesh_has_color() ? 1 : 0;
	stride += sc_multimesh_has_custom_data() ? 1 : 0;
	return stride;
}

void vertex_shader(vec3 vertex_input,
#ifdef NORMAL_USED
		in vec3 normal_input,
#endif
#ifdef TANGENT_USED
		in vec3 tangent_input,
		in vec3 binormal_input,
#endif
		in uint instance_index, in uint multimesh_offset, in SceneData scene_data, in mat3x4 in_model_matrix,
#ifdef USE_DOUBLE_PRECISION
		in vec3 model_precision,
#endif
		out vec4 screen_pos) {
#ifdef MODE_RT_CAPTURE
	scene_data.main_cam_inv_view_matrix[3].xyz = rt_capture_main_camera(scene_data.main_cam_inv_view_matrix[3].xyz);
#endif
	// Only where the GPU cull thins the records: a draw without a cull list (too light for a job, the cull off, its lists
	// full) draws every one, and a material that widened them for the ones left out would cast several times the shadow.
	global_shadow_texel = (sc_multimesh() && floatBitsToUint(instances.data[instance_index].compressed_aabb_position_pad.w) != 0u) ? scene_data.shadow_texel : 0.0;
	vec4 instance_custom = vec4(0.0);
#if defined(COLOR_USED)
	color_interp = color_attrib;
#endif

	mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0],
			scene_data.inv_view_matrix[1],
			scene_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

	mat4 model_matrix = transpose(mat4(in_model_matrix[0],
			in_model_matrix[1],
			in_model_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USE_DOUBLE_PRECISION
	vec3 view_precision = scene_data.inv_view_precision.xyz;
#endif

	mat3 model_normal_matrix;
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(model_matrix)));
	} else {
		model_normal_matrix = mat3(model_matrix);
	}

	mat4 matrix;
	mat4 read_model_matrix = model_matrix;
	// ASSEMBLY_MATRIX, ASSEMBLY_CUSTOM: the plant (assembly) a vertex belongs to, in world space, and its custom data. A
	// mesh part's are its owner's (RenderingServer.mesh_set_parts): the instance (a single instance's part), or the
	// instance times the MultiMesh record it is drawn under. Any other draw is its own assembly: MODEL_MATRIX (the
	// record's transform included), INSTANCE_CUSTOM.
	mat4 assembly_matrix = model_matrix;
	// ASSEMBLY_PART_MATRIX: a part record's own transform, in its owner's space. Identity for any other draw.
	mat4 assembly_part_matrix = mat4(1.0);
	vec4 assembly_custom = vec4(0.0);

	if (sc_multimesh()) {
		//multimesh, instances are for it

#ifdef USE_PARTICLE_TRAILS
		uint trail_size = (instances.data[instance_index].flags >> INSTANCE_FLAGS_PARTICLE_TRAIL_SHIFT) & INSTANCE_FLAGS_PARTICLE_TRAIL_MASK;
		uint stride = 3 + 1 + 1; //particles always uses this format

		// A MultiMesh with instance bones uses the same layout and reads its current motion-vector half.
		uint record_offset = bool(instances.data[instance_index].flags & INSTANCE_FLAGS_PARTICLES) ? 0u : multimesh_offset;
		uint offset = stride * (trail_size * INSTANCE_INDEX + record_offset);

#ifdef COLOR_USED
		vec4 pcolor;
#endif
		{
			uint boffset = offset + bone_attrib.x * stride;
			matrix = mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.x;
#ifdef COLOR_USED
			pcolor = transforms.data[boffset + 3] * weight_attrib.x;
#endif
		}
		if (weight_attrib.y > 0.001) {
			uint boffset = offset + bone_attrib.y * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.y;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.y;
#endif
		}
		if (weight_attrib.z > 0.001) {
			uint boffset = offset + bone_attrib.z * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.z;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.z;
#endif
		}
		if (weight_attrib.w > 0.001) {
			uint boffset = offset + bone_attrib.w * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.w;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.w;
#endif
		}
		// Four of a vertex's weights: less than 1 in all on a mesh that has eight.
		float weight_total = max(matrix[3].w, 1e-6);
		matrix /= weight_total;
#ifdef COLOR_USED
		pcolor /= weight_total;
#endif

		instance_custom = transforms.data[offset + 4];

#ifdef COLOR_USED
		color_interp *= pcolor;
#endif

#else
		uint stride = multimesh_stride();
		uint offset = stride * (INSTANCE_INDEX + multimesh_offset);

		if (sc_multimesh_format_2d()) {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
			offset += 2;
		} else {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], transforms.data[offset + 2], vec4(0.0, 0.0, 0.0, 1.0));
			offset += 3;
		}

		if (sc_multimesh_has_color()) {
#ifdef COLOR_USED
			color_interp *= transforms.data[offset];
#endif
			offset += 1;
		}

		if (sc_multimesh_has_custom_data()) {
			instance_custom = transforms.data[offset];
		}

		assembly_custom = instance_custom;
		if (ASSEMBLY_PART_COUNT != 0u) {
			// Under the record: owner space to the record's, then the part record's own colour and custom data.
			assembly_matrix = model_matrix * transpose(matrix);
			mat4 part_rows = assembly_part_rows();
			assembly_part_matrix = transpose(part_rows);
			matrix = part_rows * matrix;
			uint o = vertex_assembly_part * ASSEMBLY_PART_STRIDE + 3u;
			if (ASSEMBLY_PART_HAS_COLOR) {
#ifdef COLOR_USED
				color_interp *= assembly_parts.data[o];
#endif
				o += 1u;
			}
			instance_custom = ASSEMBLY_PART_HAS_CUSTOM ? assembly_parts.data[o] : vec4(0.0);
		} else if (ASSEMBLY_OWNER_SINGLE) {
			assembly_part_matrix = transpose(matrix);
			assembly_custom = vec4(0.0);
		} else {
			assembly_matrix = model_matrix * transpose(matrix);
		}

#endif
		//transpose
		matrix = transpose(matrix);
#if !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED) || defined(MODEL_MATRIX_USED)
		// Normally we can bake the multimesh transform into the model matrix, but when using double precision
		// we avoid baking it in so we can emulate high precision.
		read_model_matrix = model_matrix * matrix;
#if !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED)
		model_matrix = read_model_matrix;
#endif // !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED)
#endif // !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED) || defined(MODEL_MATRIX_USED)
		model_normal_matrix = model_normal_matrix * mat3(matrix);
	}

	vec3 vertex = vertex_input;
#ifdef NORMAL_USED
	vec3 normal_highp = normal_input;
#endif

#ifdef TANGENT_USED
	vec3 tangent = tangent_input;
	vec3 binormal = binormal_input;
#endif

#ifdef UV_USED
	uv_interp = uv_attrib;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	uv2_interp = uv2_attrib;
#endif

	vec4 uv_scale = instances.data[instance_index].uv_scale;

	if (uv_scale != vec4(0.0)) { // Compression enabled
#ifdef UV_USED
		uv_interp = (uv_interp - 0.5) * uv_scale.xy;
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
		uv2_interp = (uv2_interp - 0.5) * uv_scale.zw;
#endif
	}

#ifdef OVERRIDE_POSITION
	vec4 position = vec4(1.0);
#endif

#ifdef USE_MULTIVIEW
	mat4 combined_projection = scene_data.projection_matrix;
	mat4 projection_matrix = scene_data.projection_matrix_view[ViewIndex];
	mat4 inv_projection_matrix = scene_data.inv_projection_matrix_view[ViewIndex];
	vec3 eye_offset = scene_data.eye_offset[ViewIndex].xyz;
#else
	mat4 projection_matrix = scene_data.projection_matrix;
	mat4 inv_projection_matrix = scene_data.inv_projection_matrix;
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
#endif //USE_MULTIVIEW

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (model_matrix * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	normal_highp = model_normal_matrix * normal_highp;
#endif

#ifdef TANGENT_USED

	tangent = model_normal_matrix * tangent;
	binormal = model_normal_matrix * binormal;

#endif
#endif

#ifdef Z_CLIP_SCALE_USED
	float z_clip_scale = 1.0;
#endif

// The path tracer's rest variant outputs (RT_REST_VARIANT, RT_REST_TRANSFORM): only its record pass reads them.
#ifdef RT_REST_VARIANT_USED
	int rt_rest_variant = -1;
#endif
#ifdef RT_REST_TRANSFORM_USED
	mat4 rt_rest_transform = mat4(1.0);
#endif
// RT_KEEP_0 to 2: only the path tracer's captures and rest records read them.
#ifdef RT_KEEP_USED
	uvec4 rt_keep_0 = uvec4(0u);
	uvec4 rt_keep_1 = uvec4(0u);
	uvec4 rt_keep_2 = uvec4(0u);
#endif

	float roughness_highp = 1.0;

	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0],
			scene_data.view_matrix[1],
			scene_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USE_DOUBLE_PRECISION
	mat4 modelview = read_view_matrix * model_matrix;

	// We separate the basis from the origin because the basis is fine with single point precision.
	// Then we combine the translations from the model matrix and the view matrix using emulated doubles.
	// We add the result to the vertex and ignore the final lost precision.
	vec3 model_origin = model_matrix[3].xyz;
	if (sc_multimesh()) {
		modelview = modelview * matrix;

		vec3 instance_origin = mat3(model_matrix) * matrix[3].xyz;
		model_origin = double_add_vec3(model_origin, model_precision, instance_origin, vec3(0.0), model_precision);
	}

	// Overwrite the translation part of modelview with improved precision.
	vec3 temp_precision; // Will be ignored.
	modelview[3].xyz = double_add_vec3(model_origin, model_precision, inv_view_matrix[3].xyz, view_precision, temp_precision);
	modelview[3].xyz = mat3(read_view_matrix) * modelview[3].xyz;
#else
	mat4 modelview = read_view_matrix * model_matrix;
#endif
	mat3 modelview_normal = mat3(read_view_matrix) * model_normal_matrix;
	vec2 read_viewport_size = scene_data.viewport_size * vec2(scene_data.buffer_uv_scale_x, scene_data.buffer_uv_scale_y); // VIEWPORT_SIZE: the rendered part with dynamic resolution

#ifdef POINT_SIZE_USED
	float point_size = 1.0;
#endif
#ifdef DISPLACEMENT_USED
	float displacement = 0.0;
#endif

#ifdef BILLBOARD_RENDER_MODE_USED
	billboard_apply_render_modes(modelview, modelview_normal, read_view_matrix, scene_data.main_cam_inv_view_matrix, inv_view_matrix, projection_matrix, instance_custom, OUTPUT_IS_MULTIVIEW);
#endif

#ifdef MODE_RT_CAPTURE
	// vertex()'s inputs, taken to view space like its outputs are below, but with the transforms before vertex()
	// could override MODELVIEW_MATRIX: the rest pose the path tracer's hits re-run vertex() on.
#if defined(SKIP_TRANSFORM_USED)
	vec3 rt_rest_vertex = vertex;
	vec3 rt_rest_normal = normal_highp;
	vec3 rt_rest_tangent = tangent;
	vec3 rt_rest_binormal = binormal;
#elif defined(VERTEX_WORLD_COORDS_USED)
	vec3 rt_rest_vertex = (read_view_matrix * vec4(vertex, 1.0)).xyz;
	vec3 rt_rest_normal = mat3(read_view_matrix) * normal_highp;
	vec3 rt_rest_tangent = mat3(read_view_matrix) * tangent;
	vec3 rt_rest_binormal = mat3(read_view_matrix) * binormal;
#else
	vec3 rt_rest_vertex = (modelview * vec4(vertex, 1.0)).xyz;
	vec3 rt_rest_normal = modelview_normal * normal_highp;
	vec3 rt_rest_tangent = modelview_normal * tangent;
	vec3 rt_rest_binormal = modelview_normal * binormal;
#endif
#endif

#ifdef DISPLACEMENT_SPACING_USED
#ifdef MODE_RT_CAPTURE
	// The diced capture's point spacing at this point's distance (rt_rest_vertex is in view space).
	float displacement_spacing = rt_capture_displacement_spacing(length(rt_rest_vertex));
#ifdef DISPLACEMENT_MAX_USED
	displacement_spacing *= rt_capture_off_view(rt_rest_vertex); // Only a bounded relief is split coarser off view.
#endif
#else
	// A raster dice draw: the same spacing at the main camera's distance (the dice follows the camera; shadow views
	// draw the camera's dice). Other draws displace at their own vertices.
	float displacement_spacing = 0.0;
	if ((!sc_multimesh() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_DICED)) || draw_call.assembly_band_base == ASSEMBLY_BAND_BASE_DICED) {
		vec3 dsp_w = (model_matrix * vec4(vertex, 1.0)).xyz;
		displacement_spacing = scene_data.dice_spacing_per_metre * distance(dsp_w, scene_data.main_cam_inv_view_matrix[3].xyz) + scene_data.dice_spacing;
#ifdef DISPLACEMENT_MAX_USED
		displacement_spacing *= dice_off_view((dsp_w - scene_data.main_cam_inv_view_matrix[3].xyz) * mat3(scene_data.main_cam_inv_view_matrix), scene_data.dice_view_sides, scene_data.dice_off_view_scale);
#endif
	}
#endif
#endif

	global_previous_vertex = vertex; // PREVIOUS_VERTEX: rigid motion only, where vertex() leaves it.
	{
#CODE : VERTEX
	}

#ifdef DISPLACEMENT_USED
	// DISPLACEMENT raises the point along its normal, in vertex()'s space (the path tracer dices it finer).
	vec3 displacement_dir = normalize(normal_highp);
#ifdef DISPLACEMENT_MAX_USED
	// The material's displacement_max uniform bounds its relief: it eases out as that bound shrinks to a pixel, where
	// the dicer stops splitting edges, so no line shows between tessellated and plain ground (Unreal's
	// FDisplacementFadeRange). The main camera's distance in every pass, as the dicing's.
	{
#if defined(SKIP_TRANSFORM_USED)
		vec3 fade_point = (inv_view_matrix * vec4(vertex, 1.0)).xyz;
		float fade_bound = material.m_displacement_max;
#elif defined(VERTEX_WORLD_COORDS_USED)
		vec3 fade_point = vertex;
		float fade_bound = material.m_displacement_max;
#else
		vec3 fade_point = (model_matrix * vec4(vertex, 1.0)).xyz;
		float fade_bound = material.m_displacement_max * length(mat3(model_matrix) * displacement_dir);
#endif
#ifdef MODE_RT_CAPTURE
		displacement *= rt_capture_displacement_fade(fade_bound, length(rt_rest_vertex));
#else
		displacement *= displacement_fade(fade_bound, distance(fade_point, scene_data.main_cam_inv_view_matrix[3].xyz),
				vec2(scene_data.dice_pixel_per_metre, scene_data.dice_pixel), vec2(scene_data.dice_fade_scale, scene_data.dice_fade_bias));
#endif
	}
#endif
	vertex += displacement_dir * displacement;
#endif

	float roughness = roughness_highp;
#ifdef NORMAL_USED
	vec3 normal = normal_highp;
#endif

// using local coordinates (default)
#if !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

	vertex = (modelview * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	normal = modelview_normal * normal;
#endif

#ifdef TANGENT_USED

	binormal = modelview_normal * binormal;
	tangent = modelview_normal * tangent;
#endif
#endif // !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (read_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef NORMAL_USED
	normal = (read_view_matrix * vec4(normal, 0.0)).xyz;
#endif

#ifdef TANGENT_USED
	binormal = (read_view_matrix * vec4(binormal, 0.0)).xyz;
	tangent = (read_view_matrix * vec4(tangent, 0.0)).xyz;
#endif
#endif

#ifdef MODE_RT_CAPTURE
#ifdef RT_KEEP_USED
	rt_capture_store_kept(rt_keep_0, rt_keep_1, rt_keep_2);
#endif
	if (rt_capture_records()) {
#if defined(RT_REST_VARIANT_USED) && defined(RT_REST_TRANSFORM_USED)
		rt_capture_store_record(rt_rest_variant, rt_rest_transform, sc_multimesh() && rt_capture_unused_copy(matrix));
#else
		rt_capture_store_record(-1, mat4(1.0), true);
#endif
	} else {
		rt_capture_store(vertex, normal, tangent, binormal, rt_rest_vertex, rt_rest_normal, rt_rest_tangent, rt_rest_binormal, sc_multimesh() && rt_capture_unused_copy(matrix));
	}
#endif

	vertex_interp = vertex;

	// Normalize TBN vectors before interpolation, per MikkTSpace.
	// See: http://www.mikktspace.com/
#ifdef NORMAL_USED
	normal_interp = normalize(normal);
#endif

#ifdef TANGENT_USED
	tangent_interp = normalize(tangent);
	binormal_interp = normalize(binormal);
#endif

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_DUAL_PARABOLOID

	vertex_interp.z *= scene_data.dual_paraboloid_side;

	dp_clip = vertex_interp.z; //this attempts to avoid noise caused by objects sent to the other parabolloid side due to bias

	//for dual paraboloid shadow mapping, this is the fastest but least correct way, as it curves straight edges

	vec3 vtx = vertex_interp;
	float distance = length(vtx);
	vtx = normalize(vtx);
	vtx.xy /= 1.0 - vtx.z;
	vtx.z = (distance / scene_data.z_far);
	vtx.z = vtx.z * 2.0 - 1.0;
	vertex_interp = vtx;

#endif

#endif //MODE_RENDER_DEPTH

#ifdef OVERRIDE_POSITION
	VS_POSITION = position;
#else
	VS_POSITION = projection_matrix * vec4(vertex_interp, 1.0);
#endif

#ifdef USE_MULTIVIEW
	combined_projected = combined_projection * vec4(vertex_interp, 1.0);
#endif

#ifdef MOTION_VECTORS
	screen_pos = VS_POSITION;
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
	diffuse_light_interp = vec4(0.0);
	specular_light_interp = vec4(0.0);

#ifdef USE_MULTIVIEW
	vec3 view = -normalize(vertex_interp - eye_offset);
	vec2 clip_pos = clamp((combined_projected.xy / combined_projected.w) * 0.5 + 0.5, 0.0, 1.0);
#else
	vec3 view = -normalize(vertex_interp);
	vec2 clip_pos = clamp((VS_POSITION.xy / VS_POSITION.w) * 0.5 + 0.5, 0.0, 1.0);
#endif

	uvec2 screen_size = uvec2(1.0 / scene_data.screen_pixel_size);
	uvec2 screen_pixel = clamp(uvec2(clip_pos * vec2(screen_size)), uvec2(0), screen_size - uvec2(1));
	uvec2 cluster_pos = screen_pixel >> implementation_data.cluster_shift;
	uint cluster_offset = (implementation_data.cluster_width * cluster_pos.y + cluster_pos.x) * (implementation_data.max_cluster_element_count_div_32 + 32);
	uint cluster_z = uint(clamp((-vertex_interp.z / scene_data.z_far) * 32.0, 0.0, 31.0));

	{ //omni lights

		uint cluster_omni_offset = cluster_offset;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_omni_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_omni_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);
			uint merged_mask = mask;

			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);
				uint light_index = 32 * i + bit;

				if (!bool(omni_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (omni_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_omni_vertex(light_index, vertex, view, normal, roughness,
						diffuse_light_interp.rgb, specular_light_interp.rgb);
			}
		}
	}

	{ //spot lights
		uint cluster_spot_offset = cluster_offset + implementation_data.cluster_type_size;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_spot_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_spot_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);
			uint merged_mask = mask;

			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				uint light_index = 32 * i + bit;

				if (!bool(spot_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (spot_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_spot_vertex(light_index, vertex, view, normal, roughness,
						diffuse_light_interp.rgb, specular_light_interp.rgb);
			}
		}
	}

	{ // Directional light.

		// We process the first directional light separately as it may have shadows.
		vec3 directional_diffuse = vec3(0.0);
		vec3 directional_specular = vec3(0.0);

		for (uint i = 0; i < scene_data.directional_light_count; i++) {
			if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
				continue; // Not masked, skip.
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip.
			}
			if (i == 0) {
				light_compute_vertex(normal, directional_lights.data[0].direction, view,
						directional_lights.data[0].color * directional_lights.data[0].energy,
						true, roughness,
						directional_diffuse,
						directional_specular);
			} else {
				light_compute_vertex(normal, directional_lights.data[i].direction, view,
						directional_lights.data[i].color * directional_lights.data[i].energy,
						true, roughness,
						diffuse_light_interp.rgb,
						specular_light_interp.rgb);
			}
		}

		// Calculate the contribution from the shadowed light so we can scale the shadows accordingly.
		float diff_avg = dot(diffuse_light_interp.rgb, vec3(0.33333));
		float diff_dir_avg = dot(directional_diffuse, vec3(0.33333));
		if (diff_avg > 0.0) {
			diffuse_light_interp.a = diff_dir_avg / (diff_avg + diff_dir_avg);
		} else {
			diffuse_light_interp.a = 1.0;
		}

		diffuse_light_interp.rgb += directional_diffuse;

		float spec_avg = dot(specular_light_interp.rgb, vec3(0.33333));
		float spec_dir_avg = dot(directional_specular, vec3(0.33333));
		if (spec_avg > 0.0) {
			specular_light_interp.a = spec_dir_avg / (spec_avg + spec_dir_avg);
		} else {
			specular_light_interp.a = 1.0;
		}

		specular_light_interp.rgb += directional_specular;
	}

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#if defined(MODE_RENDER_DEPTH) && defined(THIN_SHADOW_CASTER)
	// Towards a directional shadow pass's light (orthogonal, so nothing moves sideways); 0 in every other pass.
	VS_POSITION.z += projection_matrix[2][2] * scene_data.thin_caster_push;
#endif
#ifdef MODE_RENDER_DEPTH
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_PANCAKE_SHADOWS)) {
		if (VS_POSITION.z >= 0.9999) {
			VS_POSITION.z = 0.9999;
		}
	}
#endif
#ifdef MODE_RENDER_MATERIAL
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_UV2_MATERIAL)) {
		vec2 uv_dest_attrib;
		if (uv_scale != vec4(0.0)) {
			uv_dest_attrib = (uv2_attrib.xy - 0.5) * uv_scale.zw;
		} else {
			uv_dest_attrib = uv2_attrib.xy;
		}

		vec2 uv_offset = unpackHalf2x16(draw_call.uv_offset);
		VS_POSITION.xy = (uv_dest_attrib + uv_offset) * 2.0 - 1.0;
		VS_POSITION.z = 0.00001;
		VS_POSITION.w = 1.0;
	}
#endif

#ifdef Z_CLIP_SCALE_USED
	if (!bool(scene_data.flags & SCENE_DATA_FLAGS_IN_SHADOW_PASS)) {
		VS_POSITION.z = mix(VS_POSITION.w, VS_POSITION.z, z_clip_scale);
	}
#endif

#ifdef POINT_SIZE_USED
	if (sc_emulate_point_size) {
		vec2 point_coords[6] = vec2[](
				vec2(0, 1),
				vec2(0, 0),
				vec2(1, 1),
				vec2(0, 0),
				vec2(1, 0),
				vec2(1, 1));

		vec2 point_coord = point_coords[VS_VERTEX_INDEX % 6];
		VS_POSITION.xy += (point_coord * 2.0 - 1.0) * (point_size / scene_data.viewport_size) * VS_POSITION.w;

#ifdef POINT_COORD_USED
		point_coord_interp = point_coord;
#endif
	} else {
		VS_POINT_SIZE = point_size;
	}
#endif
}

void _unpack_vertex_attributes(vec4 p_vertex_in, vec3 p_compressed_aabb_position, vec3 p_compressed_aabb_size,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
		vec4 p_normal_in,
#ifdef NORMAL_USED
		out vec3 r_normal,
#endif
		out vec3 r_tangent,
		out vec3 r_binormal,
#endif
		out vec3 r_vertex) {

	r_vertex = p_vertex_in.xyz * p_compressed_aabb_size + p_compressed_aabb_position;
#ifdef NORMAL_USED
	r_normal = oct_to_vec3(p_normal_in.xy * 2.0 - 1.0);
#endif

#if defined(NORMAL_USED) || defined(TANGENT_USED)

	float binormal_sign;

	// This works because the oct value (0, 1) maps onto (0, 0, -1) which encodes to (1, 1).
	// Accordingly, if p_normal_in.z contains octahedral values, it won't equal (0, 1).
	if (p_normal_in.z > 0.0 || p_normal_in.w < 1.0) {
		// Uncompressed format.
		vec2 signed_tangent_attrib = p_normal_in.zw * 2.0 - 1.0;
		r_tangent = oct_to_vec3(vec2(signed_tangent_attrib.x, abs(signed_tangent_attrib.y) * 2.0 - 1.0));
		binormal_sign = sign(signed_tangent_attrib.y);
		r_binormal = normalize(cross(r_normal, r_tangent) * binormal_sign);
	} else {
		// Compressed format.
		float angle = p_vertex_in.w;
		binormal_sign = angle > 0.5 ? 1.0 : -1.0; // 0.5 does not exist in UNORM16, so values are either greater or smaller.
		angle = abs(angle * 2.0 - 1.0) * M_PI; // 0.5 is basically zero, allowing to encode both signs reliably.
		vec3 axis = r_normal;
		axis_angle_to_tbn(axis, angle, r_tangent, r_binormal, r_normal);
		r_binormal *= binormal_sign;
	}
#endif
}

#ifdef MOTION_PREVIOUS_VERTEX
// The instance's transform and its MultiMesh record (every field: the transform, colour and custom data) as last
// frame's.
bool previous_vertex_same_instance(uint p_instance_index) {
	mat3x4 pt = instances.data[p_instance_index].prev_transform;
	mat3x4 ct = instances.data[p_instance_index].transform;
	bool same = all(equal(pt[0], ct[0])) && all(equal(pt[1], ct[1])) && all(equal(pt[2], ct[2]));
#ifdef USE_DOUBLE_PRECISION
	same = same && all(equal(instances.data[p_instance_index].prev_model_precision.xyz, instances.data[p_instance_index].model_precision.xyz));
#endif
	if (sc_multimesh() && same && draw_call.multimesh_motion_vectors_previous_offset != draw_call.multimesh_motion_vectors_current_offset) {
		uint stride = multimesh_stride();
		uint o_prev = stride * (INSTANCE_INDEX + draw_call.multimesh_motion_vectors_previous_offset);
		uint o_cur = stride * (INSTANCE_INDEX + draw_call.multimesh_motion_vectors_current_offset);
		for (uint k = 0u; k < stride; k++) {
			same = same && all(equal(transforms.data[o_prev + k], transforms.data[o_cur + k]));
		}
	}
	return same;
}

// Last frame's clip position of PREVIOUS_VERTEX: the same transforms the previous-frame call applies after vertex()
// (last frame's instance transform, MultiMesh record and camera), in the same order, so a PREVIOUS_VERTEX equal to
// that call's VERTEX gives the same bits.
vec4 previous_vertex_clip(vec3 p_vertex, uint p_instance_index) {
	// One call for the whole draw: this frame's transforms are last frame's, and vertex_shader() has read them already.
	mat3x4 pt = sc_motion_one_call() ? instances.data[p_instance_index].transform : instances.data[p_instance_index].prev_transform;
	mat4 model_matrix = transpose(mat4(pt[0], pt[1], pt[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 matrix = mat4(1.0);
	if (sc_multimesh()) {
		uint offset = multimesh_stride() * (INSTANCE_INDEX + (sc_motion_one_call() ? draw_call.multimesh_motion_vectors_current_offset : draw_call.multimesh_motion_vectors_previous_offset));
		if (sc_multimesh_format_2d()) {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
		} else {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], transforms.data[offset + 2], vec4(0.0, 0.0, 0.0, 1.0));
		}
		matrix = transpose(assembly_part_rows() * matrix);
#ifndef USE_DOUBLE_PRECISION
		model_matrix = model_matrix * matrix;
#endif
	}
	mat4 read_view_matrix = transpose(mat4(scene_data_block.prev_data.view_matrix[0],
			scene_data_block.prev_data.view_matrix[1],
			scene_data_block.prev_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
#ifdef USE_DOUBLE_PRECISION
	// As vertex_shader(): the basis in single precision, the origins added in emulated doubles.
	mat4 inv_view_matrix = transpose(mat4(scene_data_block.prev_data.inv_view_matrix[0],
			scene_data_block.prev_data.inv_view_matrix[1],
			scene_data_block.prev_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec3 model_precision = instances.data[p_instance_index].prev_model_precision.xyz;
	mat4 modelview = read_view_matrix * model_matrix;
	vec3 model_origin = model_matrix[3].xyz;
	if (sc_multimesh()) {
		modelview = modelview * matrix;
		vec3 instance_origin = mat3(model_matrix) * matrix[3].xyz;
		model_origin = double_add_vec3(model_origin, model_precision, instance_origin, vec3(0.0), model_precision);
	}
	vec3 temp_precision;
	modelview[3].xyz = double_add_vec3(model_origin, model_precision, inv_view_matrix[3].xyz, scene_data_block.prev_data.inv_view_precision.xyz, temp_precision);
	modelview[3].xyz = mat3(read_view_matrix) * modelview[3].xyz;
#else
	mat4 modelview = read_view_matrix * model_matrix;
#endif
#ifdef USE_MULTIVIEW
	mat4 projection_matrix = scene_data_block.prev_data.projection_matrix_view[ViewIndex];
#else
	mat4 projection_matrix = scene_data_block.prev_data.projection_matrix;
#endif
	return projection_matrix * vec4((modelview * vec4(p_vertex, 1.0)).xyz, 1.0);
}
#endif

void vertex_stage_main() {
#ifdef MODE_RT_CAPTURE
	rt_capture_load_call();
#endif
#ifdef MODE_VISIBILITY_IDS
	uint visibility_key = 0u;
#endif
	uint draw_instance = draw_call.instance_index;
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_DUAL_PARABOLOID) && !defined(VS_IN_FRAGMENT)
	uint listed_record = 0u;
	const bool shadow_records = sc_shadow_views() && shadow_views.records.x != 0u;
	if (sc_shadow_views()) {
		// Single-pass lamps: the instance is a face, its record says whose data it draws. The load stays in the buffer
		// whatever the flag says (compilers may hoist it, see below).
		const uint record_at = draw_call.instance_index - shadow_views.records.y + (sc_multimesh() ? 0u : uint(RAW_INSTANCE_INDEX));
		listed_record = shadow_record_list.data[shadow_records ? record_at : 0u];
		draw_instance = shadow_records ? listed_record & 0xFFFFFFu : draw_instance;
	}
#endif
	{
		// The pad holds 1 + the draw's cull list offset (RenderForwardClustered::_fill_instance_data()), 0: none.
		// Each entry: the record's index, its visibility range fade in the top byte (multimesh_cull.glsl, step 4).
#ifdef MODE_VISIBILITY_RESOLVE
		const uint cull_list = 0u; // The pixel's ID names the record itself, and the prepass has cut its fade.
#else
		uint cull_list = floatBitsToUint(instances.data[draw_instance].compressed_aabb_position_pad.w);
#endif
		// A mesh part under MultiMesh records draws records x part records instances: the record's slot, then the part.
		uint raw_instance = uint(RAW_INSTANCE_INDEX);
		// Its draw's records start at its band's list start (band x count x views); each draws the first
		// assembly_band_parts part records (thinned per level of detail).
		uint parts = ASSEMBLY_PART_COUNT;
		// Parts tested one by one: the first instance's top bit is set and the rest is where the cull listed each instance
		// that shows, by the index it has with every part drawn (multimesh_cull.glsl, MODE_PART_CULL).
		if (parts != 0u && sc_multimesh() && cull_list != 0u && (raw_instance & 0x80000000u) != 0u) {
			raw_instance = cull_lists.data[raw_instance & 0x7FFFFFFFu];
		}
		uint kept = max(draw_call.assembly_band_parts, 1u);
		uint rel = parts != 0u ? raw_instance - draw_call.assembly_band_base * parts : raw_instance;
		uint record_slot = parts != 0u ? draw_call.assembly_band_base + rel / kept : raw_instance;
		vertex_assembly_part = parts != 0u ? rel % kept : 0u;
#ifdef MODE_RT_CAPTURE
		// A capture of some owner records only (plant-assemblies.md step 7c), or of some rigged plants (step 7e): its
		// slot r is the r-th listed record.
		uint rt_record_list = rt_capture_params.data[draw_call.instance_index].record_list;
		if (rt_record_list != 0u) {
			record_slot = rt_capture_record_lists.data[rt_record_list - 1u + record_slot];
		}
#endif
		vertex_assembly_scale = parts != 0u ? sqrt(float(parts) / float(kept)) : 1.0;
		uint cull_entry = (sc_multimesh() && cull_list != 0u) ? cull_lists.data[cull_list - 1u + record_slot] : 0u;
		uint entry_record = cull_entry & 0xFFFFFFu;
#ifdef SHADOW_VIEWS_USED
		// A multi-view job's entry holds the cascade above its record (bits 22-23).
		if (sc_shadow_views() && bool(instances.data[draw_instance].flags & INSTANCE_FLAGS_SHADOW_VIEW_FROM_CULL)) {
			entry_record = cull_entry & 0x3FFFFFu;
		}
#endif
		vertex_instance_index = (sc_multimesh() && cull_list != 0u) ? int(entry_record) : int(record_slot);
		vertex_record_fade = cull_entry >> 24u;
#ifdef MODE_VISIBILITY_IDS
		// A GPU-culled record's key: its slot in the job's list region (draw's list start + record), unique per job
		// and band. The visible-record filter (multimesh_cull.glsl, step 5j) marks what reached a pixel.
		visibility_key = (sc_multimesh() && cull_list != 0u) ? (0x80000000u | (cull_list - 1u + uint(vertex_instance_index))) : 0u;
		// A draw the visibility resolve shades (RenderForwardClustered::_visibility_resolve_records()): the push constant
		// says how many bits its triangle takes (bits 0-4, 8 at least) and its LOD band (bits 5-7). The key, from bit 31:
		// 11, the record (and its part, or its cluster) and the band, then the triangle past its low byte, which the
		// fragment stage adds. The record itself, not its place in the list: phase 2 of the prepass writes the lists again.
		if ((draw_call.uv_offset & 0x80000000u) != 0u) {
			uint named = uint(vertex_instance_index);
			if (parts != 0u) {
				named = named * kept + vertex_assembly_part;
			} else {
				// Each cluster has a list of its own, as long as the records.
				const uint records = max(draw_call.assembly_band_parts, 1u);
				named += ((record_slot - draw_call.assembly_band_base) / records) * records;
			}
			visibility_key = 0xC0000000u | (((named << 3u) | ((draw_call.uv_offset >> 5u) & 7u)) << ((draw_call.uv_offset & 31u) - 8u));
		}
#endif
		// A lone mesh drawn by its clusters for the visibility resolve (docs/ideas/software-raster.md): the draw's first
		// instance is the cluster's first triangle in the cluster index buffer, so the triangle IDs name the surface's
		// triangle (bit 30: add gl_PrimitiveID); the instance is the draw's own.
		if (!sc_multimesh() && bool(instances.data[draw_instance].flags & INSTANCE_FLAGS_CLUSTER_TRIANGLE_BASE)) {
#ifdef MODE_VISIBILITY_IDS
			visibility_key = 0x40000000u | (uint(vertex_instance_index) & 0x3FFFFFFFu);
#endif
			vertex_instance_index = 0;
		}
	}
	uint instance_index = draw_instance;
#if defined(MODE_RENDER_DEPTH) && !defined(MODE_DUAL_PARABOLOID) && !defined(VS_IN_FRAGMENT)
	if (!sc_multimesh() && !shadow_records) {
#else
	if (!sc_multimesh()) {
#endif
		instance_index += INSTANCE_INDEX;
	}

	// The record's fade goes to the fragment in the top byte (instance data indices stay far below 2^24).
	instance_index_interp = instance_index | (vertex_record_fade << 24u);
#ifdef MODE_VISIBILITY_IDS
	visibility_record_interp = visibility_key;
#endif

	// This frame's vertex first: the one-call path compares it with last frame's.
	vec3 vertex;
#ifdef NORMAL_USED
	vec3 normal;
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	vec3 tangent;
	vec3 binormal;
#endif

	_unpack_vertex_attributes(
			vertex_angle_attrib,
			instances.data[instance_index].compressed_aabb_position_pad.xyz,
			instances.data[instance_index].compressed_aabb_size_pad.xyz,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			axis_tangent_attrib,
#ifdef NORMAL_USED
			normal,
#endif
			tangent,
			binormal,
#endif
			vertex);

#ifdef MOTION_VECTORS
	// Previous vertex.
	vec3 prev_vertex;
#ifdef NORMAL_USED
	vec3 prev_normal;
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	vec3 prev_tangent;
	vec3 prev_binormal;
#endif

	_unpack_vertex_attributes(
			previous_vertex_attrib,
			instances.data[instance_index].compressed_aabb_position_pad.xyz,
			instances.data[instance_index].compressed_aabb_size_pad.xyz,

#if defined(NORMAL_USED) || defined(TANGENT_USED)
			previous_normal_attrib,
#ifdef NORMAL_USED
			prev_normal,
#endif
			prev_tangent,
			prev_binormal,
#endif
			prev_vertex);

#ifdef MOTION_PREVIOUS_VERTEX
	// One call (step 3g): where nothing but time and the camera changed since last frame (the same vertex stream, so no
	// skinning or blend shape moved it; the same instance transform; the same MultiMesh record, so its buffer was not
	// rewritten), the material's PREVIOUS_VERTEX gives last frame's position and the previous-frame call is skipped.
	// vertex() then sees this frame's MODEL_MATRIX and INSTANCE_CUSTOM, which are last frame's too. Anything else
	// takes the two calls, as before.
	// sc_motion_one_call(): the CPU found all of that for the whole draw.
	global_previous_vertex_wanted = sc_motion_one_call() || (bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_MOTION_PREVIOUS_VERTEX) && prev_vertex == vertex && previous_vertex_same_instance(instance_index));
	if (!global_previous_vertex_wanted)
#endif
	{
		global_time = scene_data_block.prev_data.time;
		global_previous_frame = true;
		vertex_shader(prev_vertex,
#ifdef NORMAL_USED
				prev_normal,
#endif
#ifdef TANGENT_USED
				prev_tangent,
				prev_binormal,
#endif
				instance_index, draw_call.multimesh_motion_vectors_previous_offset, scene_data_block.prev_data, instances.data[instance_index].prev_transform,
#ifdef USE_DOUBLE_PRECISION
				instances.data[instance_index].prev_model_precision.xyz,
#endif
				prev_screen_position);
	}
#else
	// Unused output.
	vec4 screen_position;
#endif

	// Current vertex.
	global_time = scene_data_block.data.time;
	global_prev_time = scene_data_block.prev_data.time;
	global_previous_frame = false;
#ifdef SHADOW_VIEWS_USED
	if (sc_shadow_views()) {
		// The cascade: from the culled record's slot for a GPU-culled MultiMesh, else from the instance's flags. Its
		// scene data already maps the cascade onto its rectangle of the atlas; the clip planes keep it there.
		uint view_flags = instances.data[instance_index].flags;
		uint cull_list = floatBitsToUint(instances.data[draw_instance].compressed_aabb_position_pad.w);
		// Only a GPU-culled MultiMesh has a cull list: elsewhere the pad is not one (sc_multimesh(), as the record read
		// above). The entry's index is chosen before the load and the load always reads inside the buffer: compilers
		// may hoist a load above the condition that guards it (lavapipe does), and a hoisted read at "0 - 1 + index"
		// faulted (bamboo raster shot, 15 Dec). The view is kept inside the bound views for the same reason.
		const bool view_from_cull = sc_multimesh() && bool(view_flags & INSTANCE_FLAGS_SHADOW_VIEW_FROM_CULL) && cull_list != 0u;
		// No length() of a runtime array here: the Metal driver doesn't bind the sizes SPIRV-Cross asks for it.
		const uint view_at = view_from_cull ? cull_list - 1u + uint(RAW_INSTANCE_INDEX) : 0u;
		const uint view_listed = (cull_lists.data[view_at] >> 22u) & 3u;
		uint view = shadow_records ? listed_record >> 24u : view_from_cull ? view_listed : (view_flags >> INSTANCE_FLAGS_SHADOW_VIEW_SHIFT) & INSTANCE_FLAGS_SHADOW_VIEW_MASK;
		view = min(view, uint(shadow_views.rect.length()) - 1u);
		shadow_view_interp = view;
		vertex_shader(vertex,
#ifdef NORMAL_USED
				normal,
#endif
#ifdef TANGENT_USED
				tangent,
				binormal,
#endif
				instance_index, draw_call.multimesh_motion_vectors_current_offset, shadow_views.data[view], instances.data[instance_index].transform,
#ifdef USE_DOUBLE_PRECISION
				instances.data[instance_index].model_precision.xyz,
#endif
				screen_position);
		// rect: x min, x max, y min, y max of the cascade's rectangle in clip space (over w).
		vec4 r = shadow_views.rect[view];
		VS_CLIP_DISTANCE[0] = VS_POSITION.x - r.x * VS_POSITION.w;
		VS_CLIP_DISTANCE[1] = r.y * VS_POSITION.w - VS_POSITION.x;
		VS_CLIP_DISTANCE[2] = VS_POSITION.y - r.z * VS_POSITION.w;
		VS_CLIP_DISTANCE[3] = r.w * VS_POSITION.w - VS_POSITION.y;
		return;
	}
	shadow_view_interp = 0u;
	VS_CLIP_DISTANCE[0] = 1.0;
	VS_CLIP_DISTANCE[1] = 1.0;
	VS_CLIP_DISTANCE[2] = 1.0;
	VS_CLIP_DISTANCE[3] = 1.0;
#endif
	vertex_shader(vertex,
#ifdef NORMAL_USED
			normal,
#endif
#ifdef TANGENT_USED
			tangent,
			binormal,
#endif
			instance_index, draw_call.multimesh_motion_vectors_current_offset, scene_data_block.data, instances.data[instance_index].transform,
#ifdef USE_DOUBLE_PRECISION
			instances.data[instance_index].model_precision.xyz,
#endif

			screen_position);
#ifdef MOTION_PREVIOUS_VERTEX
	if (global_previous_vertex_wanted) {
		prev_screen_position = previous_vertex_clip(global_previous_vertex, instance_index);
	}
#endif
}
