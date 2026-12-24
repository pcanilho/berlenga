extends Node3D
# GPUParticlesCollisionHeightField3D, updated every frame: what stands still is kept in a layer of its own
# (rendering/particles/cache_heightfield_colliders), and the field must come out the same as drawn whole. The camera sees
# only the particles that rest on it, so its stills show the field and nothing else.
#
#   godot --path docs/bench/heightfield_cache --fixed-fps 30 -- [options]
#     --cache=0|1    the setting (1)
#     --boxes=N      still boxes (400)
#     --moving=N     sliding boxes, every second one without a shadow (12)
#     --copies=N     a MultiMesh of N spheres over 200 m x 200 m, most of them outside the field (0)
#     --cull=0|1     rendering/gpu_driven/multimesh_culling (1); 0 lands up to a centimetre off on the copies' curves
#     --single       each copy a node of its own: the reference for the other two
#     --lods         the copies have levels of detail, which the field takes by its texel: stills then differ by under one
#     --out=PREFIX   stills PREFIX_FRAME.png (field), one after each change below
#     --empty        nothing changes and nothing slides: the field is drawn twice in all
# The run: a sliding box stops, a still one goes, one gets another mesh, the field moves, then changes its resolution.
# Runs with --cache=0 and 1 must give the same stills, bit for bit, and so must runs with --copies and with
# --copies --single (BERLENGA_MM_CULL_STATS=1 prints the copies kept). With RD_PIPELINE_STATS=1 "Render Collider
# Heightfield" counts the vertices saved.

const SHOTS := [60, 160, 200, 240, 280, 320]

var args := {}
var frame := 0
var still: Array[MeshInstance3D] = []
var moving: Array[MeshInstance3D] = []
var field: GPUParticlesCollisionHeightField3D


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	ProjectSettings.set_setting("rendering/particles/cache_heightfield_colliders", int(args.get("cache", "1")) != 0)
	ProjectSettings.set_setting("rendering/gpu_driven/multimesh_culling", int(args.get("cull", "1")) != 0)
	seed(7)
	var sphere := SphereMesh.new() # 4,224 triangles each
	for i in int(args.get("boxes", "400")):
		still.append(_solid(sphere if i % 2 else BoxMesh.new(), Vector3(randf_range(-9, 9), randf_range(0, 2), randf_range(-9, 9))))
	if not args.has("empty"):
		for i in int(args.get("moving", "12")):
			var m := _solid(sphere, Vector3(-9, 2.5, -8 + i * 1.4))
			if i % 2:
				m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			moving.append(m)

	if args.has("copies"):
		_copies(int(args["copies"]), sphere)
	field = GPUParticlesCollisionHeightField3D.new()
	field.size = Vector3(20, 12, 20)
	field.resolution = GPUParticlesCollisionHeightField3D.RESOLUTION_512
	field.update_mode = GPUParticlesCollisionHeightField3D.UPDATE_MODE_ALWAYS
	add_child(field)

	var rain := GPUParticles3D.new()
	rain.amount = 20000
	rain.lifetime = 1.0
	rain.fixed_fps = 30
	rain.use_fixed_seed = true
	rain.seed = 3
	rain.visibility_aabb = AABB(Vector3(-20, -20, -20), Vector3(40, 40, 40))
	var p := ParticleProcessMaterial.new()
	p.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	p.emission_box_extents = Vector3(10, 0.1, 10)
	p.direction = Vector3.DOWN
	p.spread = 0.0
	p.initial_velocity_min = 12.0
	p.initial_velocity_max = 12.0
	p.collision_mode = ParticleProcessMaterial.COLLISION_RIGID
	p.collision_friction = 1.0
	p.collision_bounce = 0.0
	rain.process_material = p
	var drop := BoxMesh.new()
	drop.size = Vector3.ONE * 0.06
	var ink := ShaderMaterial.new()
	ink.shader = Shader.new()
	ink.shader.code = "shader_type spatial; render_mode unshaded; varying float h; void vertex() { h = (MODEL_MATRIX * vec4(VERTEX, 1.0)).y; } void fragment() { ALBEDO = vec3(fract(h), fract(h * 0.25), 0.5); }"
	drop.material = ink
	rain.draw_pass_1 = drop
	rain.position.y = 5.5
	add_child(rain)

	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 16, 14), Vector3.ZERO)
	cam.cull_mask = 1
	cam.current = true


func _copies(count: int, sphere: Mesh) -> void:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = sphere
	if args.has("lods"):
		var im := ImporterMesh.new()
		im.add_surface(Mesh.PRIMITIVE_TRIANGLES, sphere.surface_get_arrays(0))
		im.generate_lods(25, 60, [])
		mm.mesh = im.get_mesh()
	mm.instance_count = count
	for i in count:
		var side := 9.0 if i % 100 == 0 else 100.0
		mm.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3.ONE * randf_range(0.3, 1.0)), Vector3(randf_range(-side, side), randf_range(0, 2), randf_range(-side, side))))
	if args.has("single"):
		for i in count:
			_solid(mm.mesh, Vector3.ZERO).transform = mm.get_instance_transform(i)
		return
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = mm
	mi.layers = 2
	add_child(mi)


# On a layer the camera does not draw but the field does.
func _solid(mesh: Mesh, at: Vector3) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = mesh
	m.position = at
	m.layers = 2
	add_child(m)
	return m


func _process(_delta: float) -> void:
	frame += 1
	for i in moving.size():
		if i > 0 or frame < 40: # The first stops: 90 frames later it is among the still ones.
			moving[i].position.x = -9.0 + fmod(frame * 0.06 * (1.0 + i * 0.1), 18.0)
	if not args.has("empty"):
		match frame:
			165: still.pop_back().queue_free()
			205: still[1].mesh = CylinderMesh.new()
			245: field.position.x += 0.7
			285: field.resolution = GPUParticlesCollisionHeightField3D.RESOLUTION_256
	if frame in SHOTS and args.has("out"):
		_shoot("%s_%d.png" % [args["out"], frame])
	if frame > SHOTS[-1] + 2:
		get_tree().quit()


func _shoot(path: String) -> void:
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(path)
	print("shot ", path)
