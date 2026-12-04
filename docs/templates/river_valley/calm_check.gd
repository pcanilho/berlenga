extends SceneTree
# Check pair for the calm-river slicks and foam lines (ocean thread, branch only): the template hero, the features on or
# off (--plain), the weather wind (--wind=m/s); waits for the path tracer's surfaces, then --shot-frames, then saves --shot.
var main: Node
var f := 0
var plain := false
var wind := -1.0
var out := ""
var frames := 60
var ready_at := -1
func _initialize():
	for a in OS.get_cmdline_user_args():
		if a == "--plain":
			plain = true
		elif a.begins_with("--wind="):
			wind = float(a.substr(7))
		elif a.begins_with("--shot="):
			out = a.substr(7)
		elif a.begins_with("--shot-frames="):
			frames = int(a.substr(14))
	main = load("res://main.tscn").instantiate()
	root.add_child(main)
	if wind >= 0.0:
		var w = main.get_node("Weather")
		w.set("wind_speed", wind)
		print("wind_speed ", w.get("wind_speed"))
func _process(_d):
	f += 1
	if plain:
		var stack: Array[Node] = [main]
		while not stack.is_empty():
			var n: Node = stack.pop_back()
			for c in n.get_children(true):
				stack.append(c)
			if n is GeometryInstance3D:
				var mats: Array = [n.material_override]
				if n is MeshInstance3D and n.mesh != null:
					for k in n.get_surface_override_material_count():
						mats.append(n.get_active_material(k))
				for mat in mats:
					if mat is ShaderMaterial and mat.get_shader_parameter("foam_line_amount") != null and float(mat.get_shader_parameter("foam_line_amount")) != 0.0:
						mat.set_shader_parameter("slick_coverage", 0.0)
						mat.set_shader_parameter("foam_line_amount", 0.0)
						print("plain set on ", n.name)
	if ready_at < 0:
		var pend: int = root.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES)
		if (f > 30 and pend == 0) or f > 900:
			ready_at = f
			print("surfaces ready at frame ", f, " pending ", pend)
		return false
	if f == ready_at + frames:
		root.get_texture().get_image().save_png(out)
		print("saved ", out)
		quit()
	return false
