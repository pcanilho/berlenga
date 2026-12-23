extends Node3D
# Meshes, then materials and shaders, made and freed on 32 worker threads at once, as plant sets do when they load from
# the world cache, while the renderer runs. The lists they share (cluster and meshlet builds, a shader's materials, the
# material updates, the renderer's shaders) were once written from those threads without a lock, which damaged the heap.
# The two kinds run apart: work on the one keeps the threads from meeting on the other's lists. Last, every other kind of
# resource the server makes, each on its own and then all mixed: the renderer walks some of them every frame, and once
# met them half made.
#   godot --path docs/bench/worker_meshes -- --test [--rounds=N] [--only=meshes|materials|kinds]

const MESHES := 1500
const SURFACES := 4
const MATERIALS := 400

const KINDS := ["scenario", "viewport", "camera", "canvas", "canvas_item", "canvas_light", "canvas_light_occluder",
		"canvas_occluder_polygon", "canvas_texture", "environment", "camera_attributes", "compositor", "compositor_effect",
		"sky", "directional_light", "omni_light", "spot_light", "area_light", "reflection_probe", "decal", "voxel_gi",
		"lightmap", "particles", "particles_collision", "fog_volume", "visibility_notifier", "occluder", "skeleton",
		"multimesh", "instance", "mesh", "shader", "material"]

var kinds: Array = [] # The create calls of this round.
var source: ArrayMesh
var surfaces: Array # Its stored form, as a resource file holds it.
var material: ShaderMaterial
var shader: Shader
var made: Array = []
var made_lock := Mutex.new()


func _ready() -> void:
	var mesh_rounds := 10
	var material_rounds := 40
	var only := ""
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--rounds="):
			mesh_rounds = int(a.trim_prefix("--rounds="))
			material_rounds = mesh_rounds
		elif a.begins_with("--only="):
			only = a.trim_prefix("--only=")
	var cam := Camera3D.new()
	cam.position.z = 6.0
	add_child(cam)
	var sphere := SphereMesh.new()
	sphere.radial_segments = 4
	sphere.rings = 1
	material = ShaderMaterial.new()
	material.shader = _new_shader(0)
	source = ArrayMesh.new()
	for i in SURFACES:
		source.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	source.surface_set_material(0, material)
	surfaces = source.get("_surfaces")
	var shown := MeshInstance3D.new()
	shown.mesh = source
	add_child(shown)

	var ok := true
	if only in ["", "meshes"]:
		for r in mesh_rounds:
			await _round(_make_mesh, MESHES)
			ok = ok and made.size() == MESHES and made[r % MESHES].get_surface_count() == SURFACES
			# One is drawn, a few outlive the round, the rest go with their builds queued or running.
			shown.mesh = made[r % MESHES]
			made.resize(20)
			await _frames()
		print("%s: %d rounds of %d meshes made on worker threads" % ["PASS" if ok else "FAIL", mesh_rounds, MESHES])
	if only in ["", "materials"]:
		for r in material_rounds:
			shader = _new_shader(r + 1) # First asked for by the workers.
			await _round(_make_materials, MATERIALS)
			ok = ok and made.size() == MATERIALS
			await _frames()
		print("%s: %d rounds of %d materials made and freed on worker threads" % ["PASS" if ok else "FAIL", material_rounds, MATERIALS * 41])
	if only in ["", "kinds"]:
		for r in KINDS.size() + 20:
			kinds = KINDS if r >= KINDS.size() else [KINDS[r]]
			for i in 4:
				var group := WorkerThreadPool.add_group_task(_make_kind, 600, -1, true)
				while not WorkerThreadPool.is_group_task_completed(group):
					await get_tree().process_frame
				WorkerThreadPool.wait_for_group_task_completion(group)
		print("PASS: %d kinds of resources made and freed on worker threads" % KINDS.size())
	print("WORKERMESH_RESULT %s" % ("PASS" if ok else "FAIL"))
	get_tree().quit(0 if ok else 1)


func _round(p_job: Callable, p_count: int) -> void:
	made.clear()
	var group := WorkerThreadPool.add_group_task(p_job, p_count, -1, true)
	while not WorkerThreadPool.is_group_task_completed(group):
		RenderingServer.force_sync() # As PlantGenerator.make_sets() waits.
		OS.delay_usec(200)
	WorkerThreadPool.wait_for_group_task_completion(group)


func _frames() -> void:
	for f in 3:
		await get_tree().process_frame


func _new_shader(r: int) -> Shader:
	var s := Shader.new()
	s.code = "shader_type spatial;\nuniform vec4 tint = vec4(1.0);\nvoid fragment() { ALBEDO = tint.rgb * %d.0; }\n" % (r + 2)
	return s


# As a resource loader makes a mesh: duplicate() would read the source back, one worker at a time.
func _make_mesh(_i: int) -> void:
	var mesh := ArrayMesh.new()
	mesh.set("_surfaces", surfaces)
	_keep(mesh)


# Materials on one new shader, freed at once while other workers make theirs, and built-in ones of 8 sorts: workers
# race to make each sort's shader, and all but one drop theirs.
func _make_materials(i: int) -> void:
	for k in 40:
		var m := ShaderMaterial.new()
		m.shader = shader
		m.get_rid()
	var standard := StandardMaterial3D.new()
	standard.clearcoat_enabled = i & 1
	standard.rim_enabled = i & 2
	standard.vertex_color_use_as_albedo = i & 4
	standard.get_rid()
	_keep(standard)


func _make_kind(i: int) -> void:
	var rid: RID = RenderingServer.call(kinds[i % kinds.size()] + "_create")
	OS.delay_usec(100) # Some frames start in between.
	RenderingServer.free_rid(rid)


func _keep(p_what: Resource) -> void:
	made_lock.lock()
	made.append(p_what)
	made_lock.unlock()
