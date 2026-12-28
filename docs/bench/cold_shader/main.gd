extends Node3D
# How long the driver takes for one shader it has never seen, and which part of the shader costs it. Every launch, and
# every variant in it, moves a vertex and the roughness by another ten-millionth, so no driver or engine cache holds it.
#
# BERLENGA_SLOW_PIPELINE_MS=1 godot --path docs/bench/cold_shader -- --code=FILE [--defines=A,B,C]
#   --code=FILE     the shader's code, without the defines
#   --defines=...   its switches: timed all on (twice), each one off, and all off
# Also timed: without the body of vertex(), without the body of fragment(), and with a cut as fragment()'s last
# statement, which makes a depth pass compile all of it. Prints COLD variant=... ms=... after the engine's own
# SLOW PIPELINE lines of that variant, one per pipeline.

var _random := RandomNumberGenerator.new()


func _ready() -> void:
	var file := ""
	var defines := PackedStringArray()
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--code="): file = a.substr(7)
		elif a.begins_with("--defines="): defines = a.substr(10).split(",", false)
	var source := FileAccess.get_file_as_string(file)
	if source.is_empty():
		push_error("cold_shader: no --code file, or it is empty: " + file)
		get_tree().quit(1)
		return
	_random.randomize()
	var cam := Camera3D.new()
	cam.position = Vector3(0, 3, 6)
	cam.rotation_degrees.x = -25
	add_child(cam)
	add_child(DirectionalLight3D.new())
	for i in 10: # The engine's own shaders first.
		await get_tree().process_frame
	await _wait()
	await _time("plain", "shader_type spatial;\nvoid vertex() {\n}\nvoid fragment() {\n}\n")
	var all := _defined(defines)
	await _time("all", all + source)
	await _time("all_again", all + source)
	await _time("no_vertex_body", all + _emptied(source, "vertex"))
	await _time("no_fragment_body", all + _emptied(source, "fragment"))
	await _time("cut_at_the_end", all + _cut_last(source))
	for name in defines:
		var rest := defines.duplicate()
		rest.remove_at(rest.find(name))
		await _time("without_" + name, _defined(rest) + source)
	if not defines.is_empty():
		await _time("none", source)
	print("COLD done")
	get_tree().quit()


func _defined(names: PackedStringArray) -> String:
	var text := ""
	for name in names:
		text += "#define %s\n" % name
	return text


# Where the body of p_function starts and ends, or no place at all.
func _body(p_source: String, p_function: String) -> Vector2i:
	var at := p_source.rfind("void %s() {" % p_function) # The last: an earlier one is another switch's.
	if at < 0:
		return Vector2i(-1, -1)
	var begin := p_source.find("{", at) + 1
	var depth := 1
	for i in range(begin, p_source.length()):
		var c := p_source.unicode_at(i)
		if c == 123: # {
			depth += 1
		elif c == 125: # }
			depth -= 1
			if depth == 0:
				return Vector2i(begin, i)
	return Vector2i(-1, -1)


func _emptied(p_source: String, p_function: String) -> String:
	var body := _body(p_source, p_function)
	return p_source if body.x < 0 else p_source.substr(0, body.x) + "\n" + p_source.substr(body.y)


func _cut_last(p_source: String) -> String:
	var body := _body(p_source, "fragment")
	return p_source if body.x < 0 else p_source.substr(0, body.y) + "\n\tif (TIME < -1.0) {\n\t\tdiscard;\n\t}\n" + p_source.substr(body.y)


func _salted(p_source: String) -> String:
	var salt := "%.12f" % (_random.randf_range(1.0, 9.0) * 1e-7)
	for f: String in ["vertex", "fragment"]:
		var body := _body(p_source, f)
		if body.x >= 0:
			p_source = p_source.insert(body.x, "\n\t%s += %s;\n" % ["VERTEX.x" if f == "vertex" else "ROUGHNESS", salt])
	return p_source


func _time(p_name: String, p_source: String) -> void:
	var shader := Shader.new()
	shader.code = _salted(p_source)
	var material := ShaderMaterial.new()
	material.shader = shader
	var mesh := MeshInstance3D.new()
	mesh.mesh = PlaneMesh.new()
	mesh.material_override = material
	var begin := Time.get_ticks_usec()
	add_child(mesh)
	for i in 4:
		await get_tree().process_frame
	await _wait()
	print("COLD variant=%s ms=%.0f" % [p_name, (Time.get_ticks_usec() - begin) / 1000.0])
	mesh.queue_free()
	await get_tree().process_frame


func _wait() -> void:
	while RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION:
		await get_tree().process_frame
