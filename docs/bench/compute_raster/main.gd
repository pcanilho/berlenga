extends Node3D
# The sun's shadow maps drawn by the compute rasterizer (docs/ideas/software-raster.md, "Moving plants") against the
# hardware: a field of what it takes (swaying tufts, five-triangle flowers, sails over a hundred texels wide beside small
# triangles, mirrored) and of what it hands back (large boards, a cut-out material, spheres drawn by clusters).
#
# BERLENGA_COMPUTE_RASTER=1 godot --path docs/bench/compute_raster --rendering-driver vulkan -- [options]
#   --atlas           show the sun's shadow atlas in place of the picture
#   --splits=1|2|4    the sun's cascades (default 4)
#   --patches=N       cut each swaying field into N strips: that many draws of one material (default 1)
#   --frames=N        frames before the capture (default 40)
#   --out=path.png    save the last frame
# Two runs, BERLENGA_COMPUTE_RASTER=0 and 1, must save the same picture; BERLENGA_MM_CULL_STATS=1 prints what was drawn.

var atlas := false
var splits := 4
var patches := 1
var frames := 40
var out := ""
var n := 0
var swaying: Array[ShaderMaterial] = []

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a == "--atlas": atlas = true
		elif a.begins_with("--splits="): splits = int(a.substr(9))
		elif a.begins_with("--patches="): patches = int(a.substr(10))
		elif a.begins_with("--frames="): frames = int(a.substr(9))
		elif a.begins_with("--out="): out = a.substr(6)
	seed(7)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.55, 0.68, 0.85)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.3, 0.33, 0.4)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-42, 35, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 60.0
	sun.directional_shadow_mode = [DirectionalLight3D.SHADOW_ORTHOGONAL, DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS, DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS][[1, 2, 4].find(splits)]
	add_child(sun)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(80, 80)
	ground.mesh = plane
	add_child(ground)
	field(tuft_mesh(), sway_material(false), 14000, 1.0, Vector3.ONE)
	field(tuft_mesh(), sway_material(true), 1500, 0.8, Vector3.ONE)
	field(petal_mesh(0.0), sway_material(false), 60000, 1.0, Vector3.ONE)
	field(petal_mesh(4.0), sway_material(false), 260, 1.0, Vector3(1, 1, -1))
	var sphere := SphereMesh.new()
	sphere.radius = 0.12
	sphere.height = 0.24
	field(sphere, null, 300, 1.0, Vector3(-1, 1, 1))
	var board := BoxMesh.new()
	board.size = Vector3(0.1, 2.5, 1.2)
	field(board, null, 350, 0.5, Vector3.ONE)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 5.5, 13)
	cam.rotation_degrees = Vector3(-28, 0, 0)
	cam.current = true
	add_child(cam)
	if atlas:
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_DIRECTIONAL_SHADOW_ATLAS

func field(mesh: Mesh, material: Material, count: int, scale_by: float, mirror: Vector3) -> void:
	var strips := patches if material else 1
	for strip in strips:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_custom_data = true
		mm.mesh = mesh
		mm.instance_count = count * (strip + 1) / strips - count * strip / strips
		for i in mm.instance_count:
			var b := Basis(Vector3.UP, randf() * TAU).scaled(Vector3.ONE * scale_by * randf_range(0.6, 1.2))
			var x := lerpf(-22, 22, (strip + randf()) / strips)
			mm.set_instance_transform(i, Transform3D(b, Vector3(x, 0.0, randf_range(-30, 11))))
			mm.set_instance_custom_data(i, Color(randf(), randf(), randf(), randf()))
		var node := MultiMeshInstance3D.new()
		node.multimesh = mm
		node.material_override = material
		node.scale = mirror
		add_child(node)

func sway_material(cut_out: bool) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = """
shader_type spatial;
render_mode cull_disabled;
uniform float reach = 0.35;
uniform float clock = 0.0; // Frames since the scene started: TIME also counts those of the boot splash.
uniform sampler2D gusts : repeat_enable;
void vertex() {
	float t = clock + TIME * 0.0 + INSTANCE_CUSTOM.x * 6.28;
	float h = max(VERTEX.y, 0.0);
	float gust = textureLod(gusts, MODEL_MATRIX[3].xz * 0.05, 0.0).r;
	VERTEX.xz += vec2(sin(t), cos(t * 0.7)) * reach * min(h * h, 1.0) * (0.5 + gust);
}
void fragment() {
	ALBEDO = vec3(0.2, 0.45, 0.12);
	%s
}
""" % ("if (fract(UV.y * 5.0) < 0.4) { discard; }" if cut_out else "")
	var noise := Image.create(16, 16, false, Image.FORMAT_R8)
	for y in 16:
		for x in 16:
			noise.set_pixel(x, y, Color(randf(), 0, 0))
	var m := ShaderMaterial.new()
	m.shader = shader
	m.set_shader_parameter("gusts", ImageTexture.create_from_image(noise))
	swaying.push_back(m)
	return m

func tuft_mesh() -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for blade in 14:
		var turn := Basis(Vector3.UP, blade * 2.4)
		var foot := turn * Vector3(0.05 + 0.012 * blade, 0, 0)
		var base := st_count
		for k in 7:
			var y := k / 6.0
			for side: float in [-1.0, 1.0]:
				st.set_uv(Vector2(side, y))
				st.add_vertex(foot + turn * Vector3(y * y * 0.25, y * 0.8, side * 0.012 * (1.0 - y * 0.9)))
				st_count += 1
		for k in 6:
			var o := base + k * 2
			for i: int in [o, o + 1, o + 2, o + 2, o + 1, o + 3]:
				st.add_index(i)
	st_count = 0
	st.generate_normals()
	var mesh := st.commit()
	mesh.cluster_lod = false # As PlantGenerator's and TreeGenerator's: levels per copy, not per cluster.
	return mesh

var st_count := 0

# Five petals, and with pole_height a sail that high beside them: a triangle past the small ones' span.
func petal_mesh(pole_height: float) -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for petal in 5:
		var turn := Basis(Vector3.UP, petal * TAU / 5.0)
		for p: Vector3 in [Vector3(0, 0.3, 0), Vector3(-0.02, 0.32, 0.05), Vector3(0.02, 0.32, 0.05)]:
			st.set_uv(Vector2(p.x, p.y))
			st.add_vertex(turn * p)
	if pole_height > 0.0:
		for p: Vector3 in [Vector3(0, 0.1, 0), Vector3(1.5, 0.3, 0), Vector3(0, pole_height, 0)]:
			st.set_uv(Vector2(p.x, p.y))
			st.add_vertex(p)
	st.generate_normals()
	st.index()
	var mesh := st.commit()
	mesh.cluster_lod = false
	return mesh

func _process(_delta: float) -> void:
	n += 1
	for m in swaying:
		m.set_shader_parameter("clock", n / 30.0)
	if n == frames:
		await RenderingServer.frame_post_draw
		if out != "":
			get_viewport().get_texture().get_image().save_png(out)
		get_tree().quit()
