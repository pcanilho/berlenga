extends Node3D
# The sun's shadow maps and the camera's depth prepass drawn by the compute rasterizer (docs/ideas/software-raster.md,
# "Moving plants") against the hardware: a field of what it takes (swaying tufts, five-triangle flowers, sails over a hundred texels wide beside small
# triangles, mirrored) and of what it hands back (large boards, a cut-out material), and spheres and bushes drawn by clusters.
#
# BERLENGA_COMPUTE_RASTER=1 godot --path docs/bench/compute_raster --rendering-driver vulkan -- [options]
#   --atlas           show the sun's shadow atlas in place of the picture
#   --splits=1|2|4    the sun's cascades (default 4)
#   --patches=N       cut each swaying field into N strips: that many draws of one material (default 1)
#   --frames=N        frames before the capture (default 40)
#   --resolve         colour MultiMeshes from the prepass's IDs, which the camera's prepass needs: give it to every run
#   --ssao            ambient occlusion, which reads the prepass's normals
#   --view=normals    the prepass's normals in place of the picture
#   --motion          also save every pixel's motion vector (two floats), as the picture with .motion added
#   --taa             temporal antialiasing
#   --walk            the camera moves
#   --coat            the tufts have a next pass, which the hardware draws at the same depth: both passes are its own
#   --change=fog|area the captured frame is the first with depth fog, or with an area light: another colour pass
#   --out=path.png    save the last frame
# Runs with BERLENGA_COMPUTE_RASTER=0, 1 (shadow maps) and 2 (and the prepass) must save the same picture; BERLENGA_MM_CULL_STATS=1 prints what was drawn.

var atlas := false
var splits := 4
var patches := 1
var frames := 40
var out := ""
var ssao := false
var view := ""
var walk := false
var change := ""
var coat := false
var environment: Environment
var motion: MotionReader
var camera: Camera3D
var n := 0
var swaying: Array[ShaderMaterial] = []

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a == "--atlas": atlas = true
		elif a.begins_with("--splits="): splits = int(a.substr(9))
		elif a.begins_with("--patches="): patches = int(a.substr(10))
		elif a.begins_with("--frames="): frames = int(a.substr(9))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a == "--ssao": ssao = true
		elif a == "--taa": get_viewport().use_taa = true
		elif a == "--walk": walk = true
		elif a == "--coat": coat = true
		elif a.begins_with("--change="): change = a.substr(9)
		elif a.begins_with("--view="): view = a.substr(7)
		elif a == "--motion": motion = MotionReader.new()
		elif a == "--resolve":
			ProjectSettings.set_setting("rendering/forward_clustered/visibility_resolve_multimesh", true)
			ProjectSettings.set_setting("rendering/gpu_driven/prepass_compute_raster", true) # Drawn so with BERLENGA_COMPUTE_RASTER=2.
	seed(7)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.55, 0.68, 0.85)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.3, 0.33, 0.4)
	env.ssao_enabled = ssao
	var we := WorldEnvironment.new()
	we.environment = env
	environment = env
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
	var tufts := sway_material(false)
	if coat:
		var over: ShaderMaterial = tufts.duplicate()
		over.shader = Shader.new()
		over.shader.code = tufts.shader.code.replace("vec3(0.2, 0.45, 0.12)", "vec3(0.7, 0.1, 0.1)")
		tufts.next_pass = over
		swaying.push_back(over)
	field(tuft_mesh(), tufts, 14000, 1.0, Vector3.ONE)
	field(tuft_mesh(), sway_material(true), 1500, 0.8, Vector3.ONE)
	field(petal_mesh(0.0), sway_material(false), 60000, 1.0, Vector3.ONE)
	field(petal_mesh(4.0), sway_material(false), 260, 1.0, Vector3(1, 1, -1))
	var sphere := SphereMesh.new()
	sphere.radius = 0.12
	sphere.height = 0.24
	field(sphere, null, 300, 1.0, Vector3(-1, 1, 1))
	field(bush_mesh(), sway_material(false), 24, 1.0, Vector3.ONE)
	var board := BoxMesh.new()
	board.size = Vector3(0.1, 2.5, 1.2)
	field(board, null, 350, 0.5, Vector3.ONE)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 5.5, 13)
	cam.rotation_degrees = Vector3(-28, 0, 0)
	cam.current = true
	add_child(cam)
	camera = cam
	if view == "normals":
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_NORMAL_BUFFER
	if motion:
		var compositor := Compositor.new()
		compositor.compositor_effects = [motion]
		cam.compositor = compositor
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

# Six thousand triangles a copy: drawn by the clusters that show.
func bush_mesh() -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for leaf in 3000:
		var at := Vector3(sin(leaf * 2.4), 0.0, cos(leaf * 2.4)) * sqrt(leaf / 3000.0) * 0.6 + Vector3(0, 0.1 + fposmod(leaf * 0.618, 1.0) * 0.9, 0)
		var turn := Basis(Vector3(sin(leaf), 1, cos(leaf * 1.7)).normalized(), leaf * 1.3)
		for p: Vector3 in [Vector3(0, 0, 0), Vector3(-0.012, 0.03, 0), Vector3(0.012, 0.03, 0), Vector3(0.012, 0.03, 0), Vector3(-0.012, 0.03, 0), Vector3(0, 0.06, 0.01)]:
			st.set_uv(Vector2(p.x, p.y))
			st.add_vertex(at + turn * p)
	st.generate_normals()
	st.index()
	var mesh := st.commit()
	mesh.cluster_lod = false
	return mesh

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
	if walk:
		camera.position.x = n * 0.02
	for m in swaying:
		m.set_shader_parameter("clock", n / 30.0)
	if motion and n == frames - 1:
		motion.wanted = true
	if n == frames and change == "fog":
		environment.fog_mode = Environment.FOG_MODE_DEPTH
		environment.fog_enabled = true
		environment.fog_depth_end = 60.0
	if n == frames and change == "area":
		var light := AreaLight3D.new()
		light.position = Vector3(0, 3, 4)
		light.rotation_degrees.x = -90
		light.light_energy = 4.0
		light.area_range = 12.0
		add_child(light)
	if n == frames - 8:
		RenderingServer.get_perf_feature_counters() # Asks for the counts read below.
	if n == frames:
		await RenderingServer.frame_post_draw
		var reach := RenderingServer.get_perf_feature_counters()
		print("COMPUTE_RASTER_BENCH thousand triangles in compute: shadows %d of %d, camera %d of %d" % [reach.compute_shadow_ktris, reach.compute_shadow_all_ktris, reach.compute_camera_ktris, reach.compute_camera_all_ktris])
		if out != "":
			get_viewport().get_texture().get_image().save_png(out)
			if motion:
				FileAccess.open(out + ".motion", FileAccess.WRITE).store_buffer(motion.data)
		get_tree().quit()

class MotionReader extends CompositorEffect:
	var wanted := false
	var data := PackedByteArray()

	func _init() -> void:
		effect_callback_type = EFFECT_CALLBACK_TYPE_POST_TRANSPARENT
		needs_motion_vectors = true

	func _render_callback(_type: int, render_data: RenderData) -> void:
		if wanted:
			var buffers: RenderSceneBuffersRD = render_data.get_render_scene_buffers()
			var size := buffers.get_internal_size()
			# The velocity texture can't be read back: a shader copies it to a buffer that can.
			var rd := RenderingServer.get_rendering_device()
			var source := RDShaderSource.new()
			source.source_compute = COPY
			var shader := rd.shader_create_from_spirv(rd.shader_compile_spirv_from_source(source))
			var pipeline := rd.compute_pipeline_create(shader)
			var sampler := rd.sampler_create(RDSamplerState.new())
			var buffer := rd.storage_buffer_create(size.x * size.y * 8)
			var texture := RDUniform.new()
			texture.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
			texture.binding = 0
			texture.add_id(sampler)
			texture.add_id(buffers.get_velocity_texture())
			var target := RDUniform.new()
			target.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
			target.binding = 1
			target.add_id(buffer)
			var set_rid := rd.uniform_set_create([texture, target], shader, 0)
			var list := rd.compute_list_begin()
			rd.compute_list_bind_compute_pipeline(list, pipeline)
			rd.compute_list_bind_uniform_set(list, set_rid, 0)
			rd.compute_list_dispatch(list, ceili(size.x / 8.0), ceili(size.y / 8.0), 1)
			rd.compute_list_end()
			data = rd.buffer_get_data(buffer)
			wanted = false
			for rid: RID in [set_rid, buffer, sampler, pipeline, shader]:
				rd.free_rid(rid)

	const COPY := """
#version 450
layout(local_size_x = 8, local_size_y = 8) in;
layout(set = 0, binding = 0) uniform sampler2D velocity;
layout(set = 0, binding = 1, std430) writeonly buffer Target { vec2 data[]; } target;
void main() {
	ivec2 size = textureSize(velocity, 0);
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (all(lessThan(p, size))) { target.data[p.y * size.x + p.x] = texelFetch(velocity, p, 0).xy; }
}
"""
