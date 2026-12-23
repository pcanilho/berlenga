extends Node3D
# Meshes and materials made on 32 worker threads at once, as a plant set does when it loads from the world cache, while
# the renderer runs and earlier ones are freed. The lists every mesh shares (cluster builds, meshlet builds) were once
# written from those threads without a lock, which damaged the heap.
#   godot --path docs/bench/worker_meshes -- --test [--rounds=N]

const PER_ROUND := 200

var source: ArrayMesh
var material: ShaderMaterial
var made: Array[ArrayMesh] = []
var made_lock := Mutex.new()


func _ready() -> void:
	var rounds := 100
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--rounds="):
			rounds = int(a.trim_prefix("--rounds="))
	var cam := Camera3D.new()
	cam.position.z = 6.0
	add_child(cam)
	var sphere := SphereMesh.new()
	sphere.radial_segments = 6
	sphere.rings = 3
	material = ShaderMaterial.new()
	material.shader = _shader(-1)
	source = ArrayMesh.new()
	source.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	source.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	source.surface_set_material(0, material)
	var shown := MeshInstance3D.new()
	add_child(shown)

	var ok := true
	for r in rounds:
		# A new shader each round, first asked for by the workers.
		if r % 5 == 0:
			material = ShaderMaterial.new()
			material.shader = _shader(r)
		var group := WorkerThreadPool.add_group_task(_make, PER_ROUND, -1, true)
		while not WorkerThreadPool.is_group_task_completed(group):
			RenderingServer.force_sync() # As PlantGenerator.make_sets() waits.
			OS.delay_usec(200)
		WorkerThreadPool.wait_for_group_task_completion(group)
		if made.size() != PER_ROUND or made[r % PER_ROUND].get_surface_count() != 2:
			ok = false
		# One is drawn, a few outlive the round, the rest go with their builds queued or running.
		shown.mesh = made[r % PER_ROUND]
		made.resize(20)
		for f in 3:
			await get_tree().process_frame
		made.clear()
	print("%s: %d rounds of %d meshes made on worker threads" % ["PASS" if ok else "FAIL", rounds, PER_ROUND])
	print("WORKERMESH_RESULT %s" % ("PASS" if ok else "FAIL"))
	get_tree().quit(0 if ok else 1)


func _shader(r: int) -> Shader:
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nuniform vec4 tint = vec4(1.0);\nvoid fragment() { ALBEDO = tint.rgb * %d.0; }\n" % (r + 2)
	return shader


func _make(i: int) -> void:
	var mesh: ArrayMesh = source.duplicate()
	mesh.surface_set_material(1, material.duplicate())
	# Built-in materials, freed while other workers make theirs: 32 sorts, so workers also race to make one shader.
	var standard := StandardMaterial3D.new()
	standard.clearcoat_enabled = i & 1
	standard.rim_enabled = i & 2
	standard.anisotropy_enabled = i & 4
	standard.emission_enabled = i & 8
	standard.vertex_color_use_as_albedo = i & 16
	standard.get_rid()
	made_lock.lock()
	made.append(mesh)
	made_lock.unlock()
