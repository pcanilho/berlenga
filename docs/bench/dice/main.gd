# Tessellated displacement bench (docs/ideas/tessellated-displacement.md): a 4 m plane, or a field of its copies in a
# MultiMesh, whose material writes DISPLACEMENT (a sine relief, 0.25 m). The path tracer dices it to
# rendering/pathtracing/displacement_dice_rate; compare a --coarse run (32 triangles a copy) with the dense one
# (8192) at 100% crop, and time either with dicing off through override.cfg:
#   [rendering]
#   pathtracing/tessellated_displacement=false
#
# Arguments (after --):
#   --pt              path traced (else raster)
#   --coarse          32 triangles a plane instead of 8192
#   --sub=N           N subdivisions a side instead of 63 (2 (N + 1)^2 triangles)
#   --bowl            the plane is a smooth 0.9 m deep bowl: with few triangles (--sub=7) its shaded wall must not break
#                     into dark facets under a low sun (the shadow terminator, docs/ideas/bump-terminator.md)
#   --sun=DEG         the sun's height in degrees (default 35)
#   --compressed      the plane's arrays with ARRAY_FLAG_COMPRESS_ATTRIBUTES
#   --mm[=N]          an N x N MultiMesh field of the plane (default 4), relief in world space
#   --row=N           N separate planes (mesh instances) in a row going away from the camera, 4 m apart: only the
#                     near ones need dicing (count the "RT dice records" buffers with RD_MEMORY_REPORT=N)
#   --height=M        the relief's height in metres (default 0.25)
#   --bound           the shader declares displacement_max = that height, so the relief fades out and stops being
#                     diced where it spans under a pixel (rendering/pathtracing/displacement_fade_*)
#   --fade=START,END  that fade's range in pixels (END 0 turns it off)
#   --terrain         the planes wear a TerrainMaterial3D whose scans have M metres of relief instead
#   --over=H          camera H metres over one of the relief's tops (undisplaced ground), level: the raised surface must
#                     pass under it (exit 1 when the frame's lower edge shows the background)
#   --eye=H           camera H metres over the plane, 3.2 m before it, looking along the row (default 2.2, 35 down)
#   --top             camera straight above, the plane filling the frame's height
#   --spp=N           path traced samples a pixel (default 4)
#   --fade-check      stills with the fade on (PATH_on.png), off (PATH_off.png) and on again (PATH_on2.png) from one
#                     launch, FADE_CHECK lines between them (tools/dice_fade_gate.py reads both)
#   --spacing         adds a 2 cm ripple gated on DISPLACEMENT_SPACING
#   --frames=N        frames before the still (default 200); the last half are timed
#   --out=PATH        still path (default user://dice.png)
# Prints DICE_BENCH frames=.. cpu_ms=.. gpu_ms=.. at the end.
extends Node3D

var _args := {}
var _vp: RID

func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var pt := _args.has("pt")
	var pm := PlaneMesh.new()
	pm.size = Vector2(4, 4)
	var sub := 3 if _args.has("coarse") else int(_arg("sub", "63"))
	pm.subdivide_width = sub
	pm.subdivide_depth = sub
	var mesh: Mesh = pm
	if _args.has("bowl"):
		mesh = _bowl(pm)
	if _args.has("compressed"):
		var am := ArrayMesh.new()
		am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, mesh.surface_get_arrays(0), [], {}, Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)
		mesh = am
	var height := float(_arg("height", "0.25"))
	var relief := "%.5f * sin(p.x * 6.0) * sin(p.z * 6.0)" % height
	if _args.has("fade"):
		_set_fade(float(_arg("fade").get_slice(",", 0)), float(_arg("fade").get_slice(",", 1)))
	if _args.has("spacing"):
		relief += " + 0.02 * (DISPLACEMENT_SPACING > 0.0 ? 1.0 - smoothstep(0.02, 0.05, DISPLACEMENT_SPACING) : 0.0) * sin(p.x * 60.0)"
	var mm := _args.has("mm")
	var sh := Shader.new()
	sh.code = "shader_type spatial;\n" + ("uniform float displacement_max = %.5f;\n" % height if _args.has("bound") else "") + "void vertex() {\n\tvec3 p = %s;\n\tDISPLACEMENT = %s%s;\n}\nvoid fragment() { ALBEDO = vec3(0.7); }\n" % [
		"(MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz" if mm or _args.has("row") else "VERTEX", "INSTANCE_CUSTOM.r * " if mm else "", relief]
	var sm: Material
	if _args.has("terrain"):
		sm = _terrain_material(height)
	else:
		sm = ShaderMaterial.new()
		sm.shader = sh
	if mm:
		var n := maxi(int(_arg("mm", "4")), 1)
		if _arg("mm") == "1":
			n = 4
		var field := MultiMesh.new()
		field.transform_format = MultiMesh.TRANSFORM_3D
		field.use_custom_data = true
		field.mesh = mesh
		field.instance_count = n * n
		var cell := 4.0 / n
		for i in n * n:
			var x := (float(i % n) - (n - 1) * 0.5) * cell
			var z := (float(i / n) - (n - 1) * 0.5) * cell
			field.set_instance_transform(i, Transform3D(Basis().scaled(Vector3(cell / 4.0, 1.0, cell / 4.0)), Vector3(x, 0, z)))
			field.set_instance_custom_data(i, Color(1, 0, 0, 1))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = field
		mmi.material_override = sm
		add_child(mmi)
	else:
		for k in maxi(int(_arg("row", "1")), 1):
			var mi := MeshInstance3D.new()
			mi.mesh = mesh
			mi.material_override = sm
			mi.position = Vector3(0, 0, -4.0 * k)
			add_child(mi)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-float(_arg("sun", "35")), 60, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2.2, 3.2)
	cam.rotation_degrees = Vector3(-35, 0, 0)
	if _args.has("over"):
		cam.position = Vector3(PI / 12.0, float(_arg("over")), PI / 12.0)
		cam.rotation_degrees = Vector3(-8, 0, 0)
	if _args.has("eye"):
		cam.position.y = float(_arg("eye"))
		cam.rotation_degrees = Vector3(-8, 0, 0)
	if _args.has("top"):
		cam.position = Vector3(0, 5.5, 0)
		cam.rotation_degrees = Vector3(-90, 0, 0)
		cam.fov = 40.0
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	if pt:
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = int(_arg("spp", "4"))
		env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	_vp = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(_vp, true)
	var frames := int(_arg("frames", "200"))
	if _args.has("fade-check"):
		await _fade_check(frames)
		return
	var cpu := 0.0
	var gpu := 0.0
	var timed := 0
	for f in frames:
		await get_tree().process_frame
		if f >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(_vp)
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(_vp)
			timed += 1
	var out := _arg("out", "user://dice.png")
	var img := get_viewport().get_texture().get_image()
	img.save_png(out)
	print("DICE_BENCH frames=%d cpu_ms=%.3f gpu_ms=%.3f out=%s" % [timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), out])
	var open := 0
	if _args.has("over"):
		# The sky, in its corner, is the one flat blue; the ground's lit and shaded greys are not.
		var sky := img.get_pixel(2, 2)
		for x in img.get_width():
			var c := img.get_pixel(x, img.get_height() - 3)
			open += int(absf(c.r - sky.r) + absf(c.g - sky.g) + absf(c.b - sky.b) < 0.02)
		print("OVER_CHECK background along the lower edge: %d of %d px" % [open, img.get_width()])
	get_tree().quit(1 if open > 0 else 0)

# The plane's grid pressed into a bowl 3.4 m wide, with the smooth surface's own normals.
func _bowl(p_plane: PlaneMesh) -> ArrayMesh:
	const DEPTH := 0.9
	const RADIUS := 1.7
	var arrays := p_plane.get_mesh_arrays()
	var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
	for i in points.size():
		var r := Vector2(points[i].x, points[i].z).length()
		if r < RADIUS:
			points[i].y = -DEPTH * 0.5 * (cos(PI * r / RADIUS) + 1.0)
			var slope := DEPTH * 0.5 * PI / RADIUS * sin(PI * r / RADIUS)
			normals[i] = Vector3(-slope * points[i].x / maxf(r, 1e-6), 1.0, -slope * points[i].z / maxf(r, 1e-6)).normalized()
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_TANGENT] = null
	var bowl := ArrayMesh.new()
	bowl.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return bowl

func _set_fade(start: float, end: float) -> void:
	ProjectSettings.set_setting("rendering/pathtracing/displacement_fade_start_pixels", start)
	ProjectSettings.set_setting("rendering/pathtracing/displacement_fade_end_pixels", end)

# A ground whose scans all have p_height metres of relief (flat maps: what is tested is that the material bounds it).
func _terrain_material(p_height: float) -> TerrainMaterial3D:
	var img := Image.create(8, 8, false, Image.FORMAT_RGBA8)
	img.fill(Color(0.5, 0.5, 0.5))
	var tex := ImageTexture.create_from_image(img)
	var m := TerrainMaterial3D.new()
	for i in TerrainMaterial3D.LAYER_MAX:
		var l := TerrainMaterialLayer.new()
		l.albedo_texture = tex
		l.normal_texture = tex
		l.height_texture = tex
		l.displacement = p_height
		m.set_layer(i, l)
	return m

func _fade_check(p_frames: int) -> void:
	var start := float(ProjectSettings.get_setting("rendering/pathtracing/displacement_fade_start_pixels"))
	var end := float(ProjectSettings.get_setting("rendering/pathtracing/displacement_fade_end_pixels"))
	var out := _arg("out", "user://dice").trim_suffix(".png")
	for phase in ["on", "off", "on2"]:
		_set_fade(start, 0.0 if phase == "off" else end)
		print("FADE_CHECK begin ", phase)
		for f in p_frames:
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s_%s.png" % [out, phase])
		print("FADE_CHECK end ", phase)
	get_tree().quit()
