// Grass patches (RT_GEOM_FLAG_REST_PATCH; docs/ideas/grass-patches.md): a rested grass tile traced as one BLAS of all its
// live blades (rest_patch_bake.glsl), one TLAS instance a tile. A hit on it is turned into the hit the blade's own
// instance would have given, before anything reads the hit: the blade's variant entry, the triangle of its variant and
// the blade's own transform, node x record x RT_REST_TRANSFORM. The code after it is then the same for both.
// Include after geometries[] is declared, in a hit group whose material has rest variants (RT_REST_VARIANTS).

bool rt_rest_patch_hit = false;
uint rt_rest_patch_slot = 0u; // The tile's slot in the rest tile table.
uint rt_rest_patch_blade = 0u; // The blade's place in the tile's live list.

void rt_rest_patch_resolve() {
	rt_rest_patch_hit = false; // The shadow callable decides several candidates in one call.
	const uint entry = uint(RT_HIT_GEOMETRY_IDX);
	const GeometryData patch_geom = geometries[entry];
	if ((patch_geom.flags & FLAG_REST_PATCH) == 0u) {
		return;
	}
	rt_rest_patch_hit = true;
	rt_rest_patch_slot = patch_geom.instance_data_layout;
	const uint triangle = uint(RT_REST_HIT_PRIMITIVE);
	rt_rest_patch_blade = triangle / patch_geom.instance_data_primitive_divisor;

	Uint32Buffer tile = Uint32Buffer((uint64_t(rt_rest_tiles.y) << 32ul | uint64_t(rt_rest_tiles.x)) + uint64_t(rt_rest_patch_slot) * 32ul);
	const uint64_t records = uint64_t(tile.v[4]) << 32ul | uint64_t(tile.v[3]);
	const uint copy = Uint32Buffer(records + (uint64_t(tile.v[6]) + uint64_t(rt_rest_patch_blade)) * 4ul).v[0];
	Uint32Buffer rest = Uint32Buffer(records + uint64_t(copy) * 64ul);
	const mat4 shape = transpose(mat4(uintBitsToFloat(uvec4(rest.v[0], rest.v[1], rest.v[2], rest.v[3])),
			uintBitsToFloat(uvec4(rest.v[4], rest.v[5], rest.v[6], rest.v[7])),
			uintBitsToFloat(uvec4(rest.v[8], rest.v[9], rest.v[10], rest.v[11])), vec4(0.0, 0.0, 0.0, 1.0)));
	GeometryData mm;
	mm.instance_data_address = uint64_t(tile.v[1]) << 32ul | uint64_t(tile.v[0]);
	mm.instance_data_layout = tile.v[2];

	mat4 record = fetch_record_transform(mm, copy);
	// The patch's instance is moved to the patch's origin (RenderRaytracing::RestTile::patch_origin).
	record[3].xyz -= vec3(bitfieldExtract(int(tile.v[5]), 0, 16), bitfieldExtract(int(tile.v[5]), 16, 16), int(tile.v[7]));
	const mat4x3 world = mat4x3(mat4(RT_OBJECT_TO_WORLD) * record * shape);
	const mat3 inverse_linear = inverse(mat3(world));
	RT_REST_SET_ENTRY(entry - patch_geom.rest_byte_offset + rest.v[12] * 2u);
	RT_REST_HIT_PRIMITIVE = RT_REST_PRIMITIVE_TYPE(triangle % patch_geom.instance_data_primitive_divisor);
	RT_OBJECT_TO_WORLD = world;
	RT_WORLD_TO_OBJECT = mat4x3(inverse_linear[0], inverse_linear[1], inverse_linear[2], -(inverse_linear * world[3]));
	// Only hashed from here on (the stochastic transmittance): a number of the blade's own, as its instance had.
	RT_INSTANCE_ID += int(rt_rest_patch_blade * 0x9E3779B1u >> 1u);
}
