// Per-entry material access. Include right after geometries[] and materials[] are declared;
// every read of materials[] goes through these.

// Material of the TLAS geometry entry p_geometry_idx, with the entry's flags and instance transparency applied.
MaterialData rt_entry_material(uint p_geometry_idx) {
	const uint material_index = geometries[p_geometry_idx].material_index;
	MaterialData mat = materials[material_index & RT_MATERIAL_INDEX_MASK];
	mat.albedo_texture |= material_index & ~RT_MATERIAL_INDEX_MASK;
	mat.flags |= geometries[p_geometry_idx].material_flags;
	return mat;
}

// The light a thin caster lets through, by its material alone (C++ RT_MaterialData::thin_light): the square roots of
// rgb, unorm10 each (a dark blade lets half a percent through: five steps of a plain unorm10).
// w: 1, or 0 when only the surface's own shader knows.
vec4 rt_entry_thin_light(uint p_geometry_idx) {
	const uint code = materials[geometries[p_geometry_idx].material_index & RT_MATERIAL_INDEX_MASK].thin_light;
	const vec3 root = vec3(uvec3(code, code >> 10u, code >> 20u) & 0x3FFu) * (1.0 / 1023.0);
	return vec4(root * root, float(code >> 31u));
}

// RT_MAT_FLAG_* of the TLAS geometry entry p_geometry_idx.
uint rt_entry_material_flags(uint p_geometry_idx) {
	return materials[geometries[p_geometry_idx].material_index & RT_MATERIAL_INDEX_MASK].flags | geometries[p_geometry_idx].material_flags;
}
