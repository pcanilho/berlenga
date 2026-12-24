extends Node3D
# Every plant's vertices, card and foot data and its boxes, for poses.py. Args: -- DIR
func _ready() -> void:
	var dir: String = OS.get_cmdline_user_args()[0]
	for n in ClassDB.class_get_enum_constants("PlantGenerator", "Preset"):
		if not n.begins_with("PRESET_") or n == "PRESET_MAX": continue
		var pg := PlantGenerator.new(); pg.seed = 3; pg.preset = ClassDB.class_get_integer_constant("PlantGenerator", n)
		var m: ArrayMesh = pg.generate()
		if m == null or m.get_surface_count() == 0: continue
		var far := PlantGenerator.get_pose_aabb(m); var near := PlantGenerator.get_pose_aabb(m, 40.0)
		var f := FileAccess.open(dir.path_join(n + ".bin"), FileAccess.WRITE); var sh: ArrayMesh = m.shadow_mesh; f.store_32(m.get_surface_count() + (sh.get_surface_count() if sh else 0))
		for b in [far, near, m.get_aabb()]:
			for v in [b.position, b.end]: for a in 3: f.store_float(v[a])
		f.store_float(PlantGenerator.get_displacement_bound(m))
		for i in m.get_surface_count() + (sh.get_surface_count() if sh else 0): # The shadow mesh's after the plant's own.
			var s: int = i % m.get_surface_count()
			var a := (m if i < m.get_surface_count() else sh).surface_get_arrays(s); var mat = m.surface_get_material(s); var v: PackedVector3Array = a[Mesh.ARRAY_VERTEX]
			var rig = mat.get_shader_parameter("rigid_sway") if mat is ShaderMaterial else null; var rw = mat.get_shader_parameter("rigid_weight") if mat is ShaderMaterial else null
			var cr = mat.get_shader_parameter("card_reduction") if mat is ShaderMaterial else null; var st = mat.get_shader_parameter("stiffness") if mat is ShaderMaterial else null
			f.store_32(v.size()); f.store_float(1.0 if rig else 0.0); f.store_float(rw if rw != null else 0.6); f.store_float(0.0 if cr == false else 1.0); f.store_float(st if st != null else 1.0)
			f.store_buffer(v.to_byte_array())
			var u = a[Mesh.ARRAY_TEX_UV2]; f.store_32(u.size() if u != null else 0)
			if u != null: f.store_buffer(u.to_byte_array())
			var c = a[Mesh.ARRAY_CUSTOM0]; f.store_32(c.size() if c is PackedFloat32Array else 0)
			if c is PackedFloat32Array: f.store_buffer(c.to_byte_array())
	get_tree().quit()
