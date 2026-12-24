# HLOD3D's stand-ins keep what their sources were set to: a source that throws no shadow has a stand-in that throws
# none, and a MultiMesh's instance colours tint its merged copies and its impostors.
#   godot --headless --path docs/bench/hlod --script res://test.gd
extends SceneTree

var _failed := 0
var _checks := 0


func _check(ok: bool, what: String) -> void:
	_checks += 1
	if not ok:
		_failed += 1
		print("HLOD FAIL: ", what)


func _box(material: Material, pos: Vector3, casts: bool) -> MeshInstance3D:
	var mesh := BoxMesh.new()
	mesh.material = material
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = pos
	if not casts:
		node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	return node


func _copies(mesh: Mesh, colours: Array, z: float) -> MultiMeshInstance3D:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = not colours.is_empty()
	mm.mesh = mesh
	mm.instance_count = 2
	for i in 2:
		mm.set_instance_transform(i, Transform3D(Basis(), Vector3(4.0 * i + 4.0, 0.0, z)))
		if not colours.is_empty():
			mm.set_instance_color(i, colours[i])
	var node := MultiMeshInstance3D.new()
	node.multimesh = mm
	return node


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var tinted := StandardMaterial3D.new()
	tinted.vertex_color_use_as_albedo = true
	var plain := StandardMaterial3D.new()
	var small := BoxMesh.new()
	small.material = tinted
	var dense := SphereMesh.new()
	dense.radial_segments = 32
	dense.rings = 24
	dense.material = tinted

	var hlod := HLOD3D.new()
	hlod.cell_size = 64.0
	hlod.levels = 2
	root.add_child(hlod)
	hlod.add_child(_box(plain, Vector3(8, 0, 8), true))
	hlod.add_child(_box(plain, Vector3(12, 0, 8), false))
	hlod.add_child(_copies(small, [Color.RED, Color.GREEN], 16.0))
	hlod.add_child(_copies(dense, [], 24.0))
	var trees := _copies(dense, [Color.RED, Color.GREEN], 32.0)
	hlod.add_child(trees)
	var unshadowed := _copies(dense, [Color.BLUE, Color.GREEN], 40.0)
	unshadowed.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	hlod.add_child(unshadowed)
	hlod.bake()

	var cells := hlod.get_node("HLODCells")
	for level in 2:
		var off := cells.get_node_or_null("L%d_0_0_unshadowed" % level) as MeshInstance3D
		_check(off != null, "level %d: a stand-in for the box without a shadow" % level)
		if off:
			_check(off.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF, "level %d: it throws none" % level)
			_check(off.mesh.get_aabb().size.x < 1.1, "level %d: it holds that box alone" % level)
		var on := cells.get_node_or_null("L%d_0_0" % level) as MeshInstance3D
		_check(on != null, "level %d: a stand-in for the rest" % level)
		if on:
			var colours := {}
			for s in on.mesh.get_surface_count():
				var c = on.mesh.surface_get_arrays(s)[Mesh.ARRAY_COLOR]
				if c != null:
					for k in c:
						colours[k] = true
			_check(colours.has(Color.RED) and colours.has(Color.GREEN), "level %d: the copies keep their colours" % level)
	_check(trees.get_node_or_null(trees.visibility_parent) != null, "the trees hang on their impostors")
	var by_shadow := {}
	for node in cells.get_children():
		if node is MultiMeshInstance3D:
			by_shadow[node.cast_shadow] = node
	_check(by_shadow.size() == 2, "impostors with and without a shadow")
	var lit := by_shadow.get(GeometryInstance3D.SHADOW_CASTING_SETTING_ON) as MultiMeshInstance3D
	if lit:
		var mm := lit.multimesh
		_check(mm.instance_count == 4 and mm.use_colors, "four impostors with colours")
		if mm.instance_count == 4 and mm.use_colors:
			_check(mm.get_instance_color(0) == Color.WHITE and mm.get_instance_color(2) == Color.RED and mm.get_instance_color(3) == Color.GREEN, "each its source's colour")
		_check(mm.mesh.surface_get_material(0).get_shader_parameter("instance_tint") == true, "the impostor takes the colour")
	# A shader over the device's 32 varyings (the renderer takes 15) is not drawn at all, and says so only in the log.
	var code: String = by_shadow.values()[0].multimesh.mesh.surface_get_material(0).shader.code
	var varyings := 0
	for line in code.split("\n"):
		varyings += 1 if line.begins_with("varying ") else 0
	_check(varyings > 0 and varyings <= 16, "the impostor shader's %d varyings fit beside the renderer's" % varyings)
	print("HLOD_TEST %d checks, %d failed" % [_checks, _failed])
	print("HLOD_RESULT ", "PASS" if _failed == 0 else "FAIL")
	quit(1 if _failed else 0)
