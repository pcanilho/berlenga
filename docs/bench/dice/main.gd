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
#   --compressed      the plane's arrays with ARRAY_FLAG_COMPRESS_ATTRIBUTES
#   --mm[=N]          an N x N MultiMesh field of the plane (default 4), relief in world space
#   --row=N           N separate planes (mesh instances) in a row going away from the camera, 4 m apart: only the
#                     near ones need dicing (count the "RT dice records" buffers with RD_MEMORY_REPORT=N)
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
	if _args.has("compressed"):
		var am := ArrayMesh.new()
		am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, pm.get_mesh_arrays(), [], {}, Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)
		mesh = am
	var relief := "0.25 * sin(p.x * 6.0) * sin(p.z * 6.0)"
	if _args.has("spacing"):
		relief += " + 0.02 * (DISPLACEMENT_SPACING > 0.0 ? 1.0 - smoothstep(0.02, 0.05, DISPLACEMENT_SPACING) : 0.0) * sin(p.x * 60.0)"
	var mm := _args.has("mm")
	var sh := Shader.new()
	sh.code = "shader_type spatial;\nvoid vertex() {\n\tvec3 p = %s;\n\tDISPLACEMENT = %s%s;\n}\nvoid fragment() { ALBEDO = vec3(0.7); }\n" % [
		"(MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz" if mm or _args.has("row") else "VERTEX", "INSTANCE_CUSTOM.r * " if mm else "", relief]
	var sm := ShaderMaterial.new()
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
	sun.rotation_degrees = Vector3(-35, 60, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 2.2, 3.2)
	cam.rotation_degrees = Vector3(-35, 0, 0)
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	if pt:
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = 4
		env.pathtracing_max_bounces = 1
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	_vp = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(_vp, true)
	var frames := int(_arg("frames", "200"))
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
	get_viewport().get_texture().get_image().save_png(out)
	print("DICE_BENCH frames=%d cpu_ms=%.3f gpu_ms=%.3f out=%s" % [timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), out])
	get_tree().quit()
