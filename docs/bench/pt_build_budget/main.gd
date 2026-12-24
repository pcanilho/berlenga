extends Node3D
# New ray tracing geometry after a camera jump (docs/ideas/pt-build-memory-budget.md): two places far apart, each of
# meshes nothing else uses, so a jump needs every one of them at once.
#   godot --path docs/bench/pt_build_budget --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- [options]
#   --budget=N      rendering/pathtracing/blas_build_memory_budget_mb (default 1; -1: no limit)
#   --meshes=N      a place (default 240): a third with two surfaces, a third with levels of detail, a third as small
#                   MultiMeshes merged into one BLAS each (RT_MERGE_ON_CPU=1 on a software renderer)
#   --out=FILE      four stills side by side: the first place, the frame after the jump, the second place once nothing
#                   waits, and the first place again
#   --compare=FILE  print how many pixels of each still differ from an earlier run's
# Prints how many frames geometry waited after each jump. RT_BUILD_BUDGET_LOG=1 prints each frame's bytes. With and
# without a limit, the stills must be the same but for the second.

const AWAY := Vector3(20000, 0, 0) # Past path tracing's reach.
const SETTLED := 24 # Frames nothing waits before a still.
const LIMIT := 2000

var budget := 1
var meshes := 240
var out := ""
var compare := ""
var camera := Camera3D.new()
var world := WorldEnvironment.new()
var shots: Array[Image] = []


func _init() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--budget="): budget = a.substr(9).to_int()
		elif a.begins_with("--meshes="): meshes = a.substr(9).to_int()
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--compare="): compare = a.substr(10)
	ProjectSettings.set_setting("rendering/pathtracing/blas_build_memory_budget_mb", budget)
	ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", true)
	ProjectSettings.set_setting("rendering/pathtracing/multimesh_merged_blas_max_triangles", 20000)
	# Not repeatable to the bit, or decided by how long a pipeline takes to compile.
	ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false)
	ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
	ProjectSettings.set_setting("rendering/pathtracing/shadow_transmittance_roulette", 0.0)
	# An object at its size limit keeps the side it was on, so it depends on the frames before (19 pixels here).
	ProjectSettings.set_setting("rendering/pathtracing/tiny_far_cull", false)


func _blob(p_seed: int, p_rings: int, p_size: float) -> Array:
	var sphere := SphereMesh.new()
	sphere.radius = p_size
	sphere.height = p_size * 2.0
	sphere.rings = p_rings
	sphere.radial_segments = p_rings * 2
	var arrays := sphere.get_mesh_arrays()
	var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	for i in points.size():
		points[i] *= 1.0 + 0.12 * sin(points[i].x * 9.0 / p_size + p_seed) * cos(points[i].y * 7.0 / p_size + p_seed * 0.7)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_TEX_UV] = null
	arrays[Mesh.ARRAY_TANGENT] = null
	return arrays


func _place(p_origin: Vector3, p_first: int) -> void:
	for i in meshes:
		var id := p_first + i
		var material := StandardMaterial3D.new()
		material.albedo_color = Color.from_hsv(fmod(id * 0.137, 1.0), 0.6, 0.8)
		var at := p_origin + Vector3(((i * 7) % 24 - 11.5) * 1.3, 0, -4.0 - (i / 24) * 3.0)
		match i % 3:
			0:
				var mesh := ArrayMesh.new()
				mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _blob(id, 24, 0.5))
				mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _blob(id + 1, 16, 0.55))
				_show(mesh, material, at)
			1:
				var importer := ImporterMesh.new()
				importer.add_surface(Mesh.PRIMITIVE_TRIANGLES, _blob(id, 32, 0.6))
				importer.generate_lods(60.0, 60.0, [])
				_show(importer.get_mesh(), material, at)
			2:
				var mesh := ArrayMesh.new()
				mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, _blob(id, 12, 0.25))
				var multimesh := MultiMesh.new()
				multimesh.transform_format = MultiMesh.TRANSFORM_3D
				multimesh.mesh = mesh
				multimesh.instance_count = 6
				for c in 6:
					multimesh.set_instance_transform(c, Transform3D(Basis(), Vector3(c % 3 - 1, c / 3 - 0.5, 0) * 0.6))
				var instance := MultiMeshInstance3D.new()
				instance.multimesh = multimesh
				instance.material_override = material
				instance.position = at
				add_child(instance)


func _show(p_mesh: Mesh, p_material: Material, p_at: Vector3) -> void:
	var instance := MeshInstance3D.new()
	instance.mesh = p_mesh
	instance.material_override = p_material
	instance.position = p_at
	add_child(instance)


func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 2
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	add_child(camera)
	camera.far = 200.0
	_place(Vector3(), 0)
	_place(AWAY, 1000)
	_run.call_deferred()


# Draws until nothing has waited for SETTLED frames; how many frames something did.
func _settle() -> int:
	var clear := 0
	var waited := 0
	for i in LIMIT:
		await RenderingServer.frame_post_draw
		if (int(RenderingServer.get_rendering_not_ready_reasons()) & RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES) == 0:
			clear += 1
			if clear >= SETTLED:
				return waited
		else:
			clear = 0
			waited = i + 1
	printerr("PT_BUILD_BUDGET never settled")
	return waited


func _look(p_origin: Vector3) -> void:
	camera.look_at_from_position(p_origin + Vector3(0, 5, 3), p_origin + Vector3(0, 0, -10))


# The path tracer's noise follows the frame count, so a still is taken on a frame both runs share.
func _still(p_frame: int) -> void:
	while Engine.get_frames_drawn() < p_frame:
		await RenderingServer.frame_post_draw
	await RenderingServer.frame_post_draw
	shots.push_back(get_viewport().get_texture().get_image())


func _run() -> void:
	_look(Vector3())
	var waits: Array[int] = [await _settle()]
	# How many frames shaders take to compile depends on their cache. A new environment gives the path tracer a new
	# viewport state, whose noise then starts on the same frame in every run.
	while Engine.get_frames_drawn() < 300:
		await RenderingServer.frame_post_draw
	world.environment = world.environment.duplicate()
	await _still(400)
	_look(AWAY)
	await _still(401)
	waits.push_back(await _settle())
	await _still(800)
	_look(Vector3())
	waits.push_back(await _settle())
	await _still(1200)
	var size := shots[0].get_size()
	var sheet := Image.create_empty(size.x * shots.size(), size.y, false, shots[0].get_format())
	for i in shots.size():
		sheet.blit_rect(shots[i], Rect2i(Vector2i(), size), Vector2i(size.x * i, 0))
	if not out.is_empty():
		sheet.save_png(out)
	var differing: Array[int] = []
	if not compare.is_empty():
		var other := Image.load_from_file(compare)
		for i in shots.size():
			var count := 0
			for y in size.y:
				for x in size.x:
					count += int(sheet.get_pixel(size.x * i + x, y).to_rgba32() != other.get_pixel(size.x * i + x, y).to_rgba32())
			differing.push_back(count)
	print("PT_BUILD_BUDGET budget=%d frames waited: %s differing pixels: %s" % [budget, waits, differing])
	get_tree().quit()
