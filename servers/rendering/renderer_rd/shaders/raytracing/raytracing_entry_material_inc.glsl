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
vec3 rt_thin_light_decode(uint p_code) {
	const vec3 root = vec3(uvec3(p_code, p_code >> 10u, p_code >> 20u) & 0x3FFu) * (1.0 / 1023.0);
	return root * root;
}

// Of a thin light code: times the hit triangle's vertex colour, see rt_entry_thin_light() (raytracing_lights_inc.glsl).
#define RT_THIN_LIGHT_VERTEX_COLOR 0x40000000u
#define RT_THIN_LIGHT_BASE_MATERIAL 0x40000000u // In thin_light_worn: a BaseMaterial3D's vertex colour, whose alpha says nothing.
#define RT_THIN_LIGHT_ALBEDO_TEXTURE 0x40000000u // In thin_light_dead: times the albedo texture's mean (its last mipmap).
// The vertex alpha of thin_light_worn: a yellowing leaf at its brightest, between living (1) and dead (0).
#define RT_THIN_LIGHT_WORN_ALPHA 0.65

// RT_MAT_FLAG_* of the TLAS geometry entry p_geometry_idx.
uint rt_entry_material_flags(uint p_geometry_idx) {
	return materials[geometries[p_geometry_idx].material_index & RT_MATERIAL_INDEX_MASK].flags | geometries[p_geometry_idx].material_flags;
}
