# Mesh shading raster passes (docs/ideas/raster-mesh-shader-clusters.md, steps 3 and 4): the same frame with
# rendering/mesh_shading/shadow_passes and opaque_passes on, then both off (--only=shadow|opaque flips just one;
# --only=occlusion flips rendering/mesh_shading/occlusion_culling, step 5; add --flip to swap views every frame). Spheres, tori, a MultiMesh and a material that moves vertices (no
# meshlet culling) cast a directional light's shadows.
#   --check        (default) prints MESH_SHADOW_TEST differing=N; 0 means the mesh path matches the vertex path.
#   --time         prints MESH_SHADOW_TIME on_ms=.. off_ms=.. (GPU render time, mean of --frames after warm-up)
#   --count=N      MultiMesh copies (default 20; --time uses 20000)
#   --frames=N     timed frames per side (default 300)
extends Node3D

var frames := 0
var mode := "check"
var count := 20
var timed := 300
var img_on: Image
var on_ms := 0.0
var only := ""
var flip := false # --flip: the camera swaps between two views every frame, so each prepass starts from the other
                  # view's pyramid (phase 2 of the two-phase occlusion must restore everything).
var cam: Camera3D

func _set_mesh(on: bool) -> void:
	if only == "nothing": # Baseline: the same frame twice.
		return
	if only == "occlusion":
		ProjectSettings.set_setting("rendering/mesh_shading/occlusion_culling", on)
		return
	if only != "opaque":
		ProjectSettings.set_setting("rendering/mesh_shading/shadow_passes", on)
	if only != "shadow":
		ProjectSettings.set_setting("rendering/mesh_shading/opaque_passes", on)
var off_ms := 0.0

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a == "--time":
			mode = "time"
			count = 20000
		elif a == "--flip":
			flip = true
		elif a.begins_with("--only="):
			only = a.get_slice("=", 1)
		elif a.begins_with("--frames="):
			timed = int(a.get_slice("=", 1))
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--count="): # After --time, which sets its own default.
			count = int(a.get_slice("=", 1))
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	if flip:
		get_viewport().use_taa = true # Motion vectors: phase 1 needs last frame's camera.
	cam = Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 6, 12), Vector3.ZERO)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(200, 200)
	ground.mesh = pm
	add_child(ground)
	for i in 6:
		var mi := MeshInstance3D.new()
		var m: Mesh = SphereMesh.new() if i % 2 == 0 else TorusMesh.new()
		mi.mesh = m
		mi.position = Vector3(-6 + i * 2.4, 1.2, 0)
		add_child(mi)
	# Mirrored copies (negative scale: the reversed cull variant), for the normal-cone test.
	for i in 2:
		var mirrored := MeshInstance3D.new()
		mirrored.mesh = TorusMesh.new()
		mirrored.position = Vector3(-3 + i * 6, 2.6, -1)
		mirrored.scale = Vector3(-1, 1, 1) if i == 0 else Vector3(1, -1, -1) * -1.0
		add_child(mirrored)
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	var sphere := SphereMesh.new()
	sphere.radial_segments = 128
	sphere.rings = 64
	mm.mesh = sphere
	mm.instance_count = count
	var side := int(ceil(sqrt(count)))
	for i in count:
		var p := Vector3(-8 + (i % side) * 0.8, 0.6, 3 + (i / side) * 0.8)
		mm.set_instance_transform(i, Transform3D(Basis().scaled(Vector3.ONE * 0.5), p))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	add_child(mmi)
	# A wall with spheres hidden behind it and tori peeking over it, for the prepass occlusion test.
	var wall := MeshInstance3D.new()
	var wm := BoxMesh.new()
	wm.size = Vector3(14, 3, 0.4)
	wall.mesh = wm
	wall.position = Vector3(0, 1.5, -6)
	add_child(wall)
	for i in 5:
		var hidden := MeshInstance3D.new()
		var hm: Mesh = SphereMesh.new() if i % 2 == 0 else TorusMesh.new()
		hidden.mesh = hm
		hidden.position = Vector3(-5 + i * 2.5, 1.0 if i % 2 == 0 else 3.0, -9)
		add_child(hidden)
	# MultiMesh copies behind the wall and peeking over it (per-copy meshlet culling).
	var hidden_mm := MultiMesh.new()
	hidden_mm.transform_format = MultiMesh.TRANSFORM_3D
	hidden_mm.mesh = TorusMesh.new()
	hidden_mm.instance_count = 12
	for i in 12:
		hidden_mm.set_instance_transform(i, Transform3D(Basis(Vector3.RIGHT, 0.4 * i), Vector3(-5.5 + i, 1.0 + 0.2 * i, -10)))
	var hidden_mmi := MultiMeshInstance3D.new()
	hidden_mmi.multimesh = hidden_mm
	add_child(hidden_mmi)
	var sh := Shader.new()
	sh.code = "shader_type spatial; varying vec3 w; void vertex() { VERTEX.y += 0.3 * sin(VERTEX.x * 4.0); w = VERTEX; } void fragment() { ALBEDO = vec3(0.5) + 0.1 * w; }"
	var smat := ShaderMaterial.new()
	smat.shader = sh
	var wob := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.subdivide_width = 16
	bm.size = Vector3(4, 1, 1)
	wob.mesh = bm
	wob.material_override = smat
	wob.position = Vector3(0, 0.8, -3)
	add_child(wob)

func _gpu_ms() -> float:
	return RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())

func _process(_delta: float) -> void:
	frames += 1
	if flip:
		if frames % 2 == 0:
			cam.look_at_from_position(Vector3(0, 6, 12), Vector3.ZERO)
		else:
			cam.look_at_from_position(Vector3(4, 3, -16), Vector3(0, 1, -6))
	if mode == "check":
		# With --flip (TAA on) both captures land on the same view and jitter phase (64 = 2 x 32).
		var first := 32 if flip else 30
		if frames == first:
			img_on = get_viewport().get_texture().get_image()
			_set_mesh(false)
		elif frames == 2 * first:
			var img_off := get_viewport().get_texture().get_image()
			var differing := 0
			for y in img_on.get_height():
				for x in img_on.get_width():
					var d := img_on.get_pixel(x, y) - img_off.get_pixel(x, y)
					if maxf(absf(d.r), maxf(absf(d.g), absf(d.b))) > 1.0 / 255.0:
						differing += 1
			print("MESH_SHADOW_TEST differing=", differing, " size=", img_on.get_size())
			get_tree().quit()
		return
	var warm := 60
	if frames > warm and frames <= warm + timed:
		on_ms += _gpu_ms()
	elif frames == warm + timed + 1:
		_set_mesh(false)
	elif frames > 2 * warm + timed + 1 and frames <= 2 * (warm + timed) + 1:
		off_ms += _gpu_ms()
	elif frames > 2 * (warm + timed) + 1:
		print("MESH_SHADOW_TIME on_ms=%.3f off_ms=%.3f copies=%d frames=%d" % [on_ms / timed, off_ms / timed, count, timed])
		get_tree().quit()
