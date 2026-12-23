extends Node3D
# Persistent path tracing slots of MultiMeshes: one that merges, one that expands and two with captured vertices. Their
# materials are edited, one is hidden and shown again and the camera moves, then a still is saved.
#   godot --path docs/bench/persistent_mm --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- out.png
# The still must be the same with rendering/pathtracing/persistent_instances off (override.cfg), and
# BERLENGA_PERSISTENT_VALIDATE=1 must print no RT_PERSISTENT_MISMATCH.
var mats := []
var n := 0
func mm(mesh: Mesh, count: int, x: float, mat: Material) -> void:
	var m := MultiMesh.new()
	m.transform_format = MultiMesh.TRANSFORM_3D
	m.mesh = mesh
	m.instance_count = count
	for i in count:
		m.set_instance_transform(i, Transform3D(Basis(), Vector3(x + (i % 4) * 0.6, 0.3 + (i / 4) * 0.6, 0)))
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = m
	mi.material_override = mat
	add_child(mi)
func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 2
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1, 5)
	add_child(cam)
	var box := BoxMesh.new()
	box.size = Vector3.ONE * 0.4
	var sph := SphereMesh.new()
	sph.radius = 0.2
	sph.height = 0.4
	for i in 2:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color(0.8, 0.1, 0.1)
		mats.push_back(m)
	mm(box, 12, -2.4, mats[0])
	mm(sph, 12, 0.5, mats[1])
	# Captured: vertex() sways with TIME; one is recoloured, both blades move every frame.
	var sh := Shader.new()
	sh.code = "shader_type spatial; uniform vec3 col : source_color = vec3(0.8, 0.1, 0.1); void vertex() { VERTEX.x += sin(TIME * 3.0 + VERTEX.y * 5.0) * 0.15; } void fragment() { ALBEDO = col; }"
	for i in 2:
		var m := ShaderMaterial.new()
		m.shader = sh
		mats.push_back(m)
	mm(box, 8, -2.4, mats[2])
	mm(sph, 8, 0.5, mats[3])
	get_child(get_child_count() - 1).position.y = -1.3
	get_child(get_child_count() - 2).position.y = -1.3
func _process(_d: float) -> void:
	n += 1
	if n == 25:
		for m in mats:
			if m is ShaderMaterial:
				m.set_shader_parameter("col", Color(0.1, 0.8, 0.1))
			else:
				m.albedo_color = Color(0.1, 0.8, 0.1)
	if n == 35: # One captured MultiMesh goes and comes back; the camera moves.
		get_child(get_child_count() - 1).visible = false
	if n == 40:
		get_child(get_child_count() - 1).visible = true
		get_viewport().get_camera_3d().position.x = 0.3
	if n == 50:
		await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		img.save_png(OS.get_cmdline_user_args()[0])
		get_tree().quit()
