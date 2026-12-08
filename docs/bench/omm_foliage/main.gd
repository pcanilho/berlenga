# Opacity micromap bench on foliage (docs/ideas/cluster-opacity-micromaps.md): bushes of alpha-cut leaf cards, path
# traced, looked at through the stand so most rays cross many cut-out texels. A/B the micromaps through override.cfg:
#   [rendering]
#   pathtracing/opacity_micromaps=false
#
# Arguments (after --):
#   --mode=standard   StandardMaterial3D with alpha scissor, static (hit group 0 micromaps)
#   --mode=custom     the same cut-out in a custom shader with render_mode rt_opacity_albedo, static
#   --mode=wind       custom, with a vertex() sway: captured surfaces (cluster BLASes where the device has them)
#   --discard         custom shaders also discard (a never-taken branch): opaque micro-triangles bake unknown-opaque
#   --bushes=N        N x N bushes (default 6), --cards=N leaf cards a bush (default 600)
#   --mm              the bushes as one MultiMesh per bush mesh (merged MultiMesh BLASes, micromaps through replicated
#                     per-primitive indices); with --mode=wind the merges are captured
#   --raster          raster instead of path traced (a check that the shaders draw)
#   --frames=N        frames before the still (default 200); the last half are timed
#   --out=PATH        still path (default user://omm.png)
# Prints OMM_BENCH frames=.. cpu_ms=.. gpu_ms=.. at the end.
extends Node3D

var _args := {}
var _vp: RID

func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)

# A leaf atlas cell: an ellipse with a midrib notch, alpha 1 inside, 0 outside (about 45% of the card is cut).
func _leaf_texture() -> Texture2D:
	var size := 256
	var img := Image.create(size, size, true, Image.FORMAT_RGBA8)
	for y in size:
		for x in size:
			var u := (x + 0.5) / size * 2.0 - 1.0
			var v := (y + 0.5) / size * 2.0 - 1.0
			var inside := u * u / 0.36 + v * v / 0.95 < 1.0 and absf(u) > 0.015
			var g := 0.35 + 0.25 * (1.0 - absf(u))
			img.set_pixel(x, y, Color(0.18, g, 0.12, 1.0 if inside else 0.0))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func _bush(rng: RandomNumberGenerator, cards: int) -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in cards:
		var centre := Vector3(rng.randf_range(-1, 1), rng.randf_range(0, 2), rng.randf_range(-1, 1)) * Vector3(1.2, 1.0, 1.2)
		var basis := Basis.from_euler(Vector3(rng.randf_range(-1.2, 1.2), rng.randf() * TAU, rng.randf_range(-0.6, 0.6)))
		var w := 0.09
		var h := 0.16
		var corners := [Vector3(-w, -h, 0), Vector3(w, -h, 0), Vector3(w, h, 0), Vector3(-w, h, 0)]
		var uvs := [Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0)]
		var n := basis * Vector3(0, 0, 1)
		for k in [0, 1, 2, 0, 2, 3]:
			st.set_normal(n)
			st.set_uv(uvs[k])
			st.add_vertex(centre + basis * corners[k])
	st.index()
	return st.commit()

func _material(mode: String, tex: Texture2D) -> Material:
	if mode == "standard":
		var m := StandardMaterial3D.new()
		m.albedo_texture = tex
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		m.alpha_scissor_threshold = 0.5
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
		return m
	var code := "shader_type spatial;\nrender_mode cull_disabled, rt_opacity_albedo;\n"
	code += "uniform sampler2D texture_albedo : source_color, filter_linear_mipmap;\nuniform vec4 albedo : source_color = vec4(1.0);\n"
	code += "uniform float alpha_scissor_threshold = 0.5;\nuniform vec3 uv1_scale = vec3(1.0);\nuniform vec3 uv1_offset = vec3(0.0);\nuniform float never = 0.0;\n"
	code += "void vertex() {\n\tUV = UV * uv1_scale.xy + uv1_offset.xy;\n"
	if mode == "wind":
		code += "\tVERTEX.x += 0.04 * sin(TIME * 1.7 + NODE_POSITION_WORLD.x * 0.6 + VERTEX.y * 1.3) * VERTEX.y;\n"
	code += "}\nvoid fragment() {\n"
	if _args.has("discard"):
		code += "\tif (never > 0.5) { discard; }\n"
	code += "\tvec4 c = texture(texture_albedo, UV) * albedo;\n\tALBEDO = c.rgb;\n\tALPHA = c.a;\n\tALPHA_SCISSOR_THRESHOLD = alpha_scissor_threshold;\n}\n"
	var sh := Shader.new()
	sh.code = code
	var m := ShaderMaterial.new()
	m.shader = sh
	m.set_shader_parameter("texture_albedo", tex)
	return m

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var mode := _arg("mode", "custom")
	var n := int(_arg("bushes", "6"))
	var cards := int(_arg("cards", "600"))
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var mat := _material(mode, _leaf_texture())
	var meshes: Array[ArrayMesh] = []
	for i in 4:
		meshes.append(_bush(rng, cards))
	var placed := [[], [], [], []] # Transforms per bush mesh, for --mm.
	for z in n:
		for x in n:
			var mesh_index := (x + z * 3) % meshes.size()
			var xform := Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3((x - (n - 1) * 0.5) * 2.6, 0, -z * 2.6))
			if _args.has("mm"):
				placed[mesh_index].append(xform)
				continue
			var mi := MeshInstance3D.new()
			mi.mesh = meshes[mesh_index]
			mi.material_override = mat
			mi.transform = xform
			add_child(mi)
	# One MultiMesh per bush mesh: the path tracer merges each into one BLAS of all its copies.
	for i in meshes.size():
		if placed[i].is_empty():
			continue
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = meshes[i]
		mm.instance_count = placed[i].size()
		for k in placed[i].size():
			mm.set_instance_transform(k, placed[i][k])
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.material_override = mat
		add_child(mmi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.3, 3.0)
	cam.rotation_degrees = Vector3(-6, 0, 0)
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	if not _args.has("raster"):
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = 1
		env.pathtracing_max_bounces = 2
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
	var out := _arg("out", "user://omm.png")
	get_viewport().get_texture().get_image().save_png(out)
	print("OMM_BENCH mode=%s frames=%d cpu_ms=%.3f gpu_ms=%.3f out=%s" % [mode, timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), out])
	get_tree().quit()
