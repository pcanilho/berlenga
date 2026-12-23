extends Node3D
# Precheck smoke (tools/precheck.sh): which material draws which pixel.
# Left half: RenderingServer.instance_geometry_set_color_material() with a pick material. The colour material (green) draws
# what the pick keeps, the quad's own (red) the rest, and nothing of a second such quad behind it (blue) shows.
# Right half: RenderingServer.shader_set_region_gate(). REGION_REACH0 is true (green) on the quad the global rect reaches,
# false (red) on the one out of it.
# --stencil: a stencil user in view as well, so the split must give way to the quad's own material, whole.
#
# --diced: the split quad is diced (tessellated displacement), so it is drawn once, with its own material.
#
# godot --path docs/bench/color_split --rendering-driver vulkan --resolution 80x40 -- [--stencil | --diced]
const UNSHADED := "shader_type spatial;\nrender_mode unshaded, shadows_disabled;\n"

var frames := 0
var stencil := false
var diced := false
var shaders: Array[Shader] = [] # a material's shader has to outlive this script's locals


func _material(p_code: String) -> ShaderMaterial:
	var m := ShaderMaterial.new()
	m.shader = Shader.new()
	m.shader.code = UNSHADED + p_code
	shaders.push_back(m.shader)
	return m


func _quad(p_at: Vector3, p_material: Material, p_size := Vector2(1.8, 1.8)) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = QuadMesh.new()
	mi.mesh.size = p_size
	mi.material_override = p_material
	mi.position = p_at
	add_child(mi)
	return mi


func _ready() -> void:
	stencil = OS.get_cmdline_user_args().has("--stencil")
	diced = OS.get_cmdline_user_args().has("--diced")
	var red := _material("void fragment() { ALBEDO = vec3(1.0, 0.0, 0.0); }")
	var green := _material("void fragment() { ALBEDO = vec3(0.0, 1.0, 0.0); }")
	var blue := _material("void fragment() { ALBEDO = vec3(0.0, 0.0, 1.0); }")
	var pick := _material("void fragment() { if (UV.x < 0.5) { discard; } }")
	var pick_other := _material("void fragment() { if (UV.x > 0.5) { discard; } }")
	if diced:
		# White, not red, if it was not diced.
		const RAISE := "varying float dice;\nvoid vertex() { DISPLACEMENT = 0.05 * sin(VERTEX.x * 6.0); dice = DISPLACEMENT_SPACING; }\n"
		red = _material(RAISE + "void fragment() { ALBEDO = dice > 0.0 ? vec3(1.0, 0.0, 0.0) : vec3(1.0); }")
		green = _material(RAISE + "void fragment() { ALBEDO = vec3(0.0, 1.0, 0.0); }")
		pick = _material(RAISE + "void fragment() { if (UV.x < 0.5) { discard; } }")
	set_meta("keep", [red, green, blue, pick, pick_other])
	RenderingServer.instance_geometry_set_color_material(_quad(Vector3(-1, 0, 0), red).get_instance(), green.get_rid(), pick.get_rid())
	RenderingServer.instance_geometry_set_color_material(_quad(Vector3(-1, 0, -1), blue).get_instance(), blue.get_rid(), pick_other.get_rid())
	var gated := _material("global uniform vec4 smoke_region;\nvoid fragment() { ALBEDO = REGION_REACH0 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0); }")
	RenderingServer.shader_set_region_gate(gated.shader.get_rid(), 0, ["smoke_region"])
	_quad(Vector3(1, 0, 0), gated)
	_quad(Vector3(6, 0, 0), gated)
	if stencil:
		var user := _material("stencil_mode write, 1;\nvoid fragment() { ALBEDO = vec3(1.0); }")
		_quad(Vector3(3, 0, 0), user, Vector2(0.4, 0.4))
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.keep_aspect = Camera3D.KEEP_HEIGHT
	cam.size = 5.0
	cam.position = Vector3(2.5, 0, 5)
	add_child(cam)


func _process(_d: float) -> void:
	frames += 1
	if frames < 12:
		return
	set_process(false)
	await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	var cam := get_viewport().get_camera_3d()
	var wrong := 0
	for w: Array in [
			["split, own", Vector3(-1.45, 0, 0), Color.RED],
			["split, picked", Vector3(-0.55, 0, 0), Color.RED if stencil or diced else Color.GREEN],
			["gate, in reach", Vector3(1, 0, 0), Color.GREEN],
			["gate, out of reach", Vector3(6, 0, 0), Color.RED]]:
		var c := img.get_pixelv(Vector2i(cam.unproject_position(w[1])))
		var ok: bool = absf(c.r - w[2].r) + absf(c.g - w[2].g) + absf(c.b - w[2].b) < 0.1
		print("%s: %s %s" % [w[0], c, "ok" if ok else "WRONG, should be %s" % w[2]])
		wrong += 0 if ok else 1
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			img.save_png(a.trim_prefix("--out="))
	print("COLOR_SPLIT done wrong=%d" % wrong)
	get_tree().quit(1 if wrong > 0 else 0)
