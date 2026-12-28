extends Node3D
# rendering/pathtracing/simulated_gas_elision: where the only gas is a waterfall's mist (PhysXWaterMist3D) the path tracer's
# shaders leave the simulated smoke's code out. The mist must look the same to the pixel, and a smoke that comes later
# (PhysXFlow3D, needs an engine built with flow_sdk=) must appear.
#
#   godot --path docs/bench/mist_only --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --elide=off      the setting off
#   --reuse          indirect light reuse on (its shaders hold no version without the smoke)
#   --enhanced       with --reuse, the enhanced reuse
#   --smoke          smoke starts beside the mist after the first still; a second still 90 frames later
#   --out=FILE.png   the still (FILE_smoke.png the second)
# Compare two launches' stills, on against off: 0 pixels may differ. BERLENGA_PT_LEAF_COUNT=N prints RT_GAS_COUNT, which says
# how many paths crossed the mist and scattered in it.

var out := "mist_only.png"
var smoke := false


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="): out = a.substr(6)
		elif a == "--smoke": smoke = true
		elif a == "--reuse": ProjectSettings.set_setting("rendering/pathtracing/indirect_reuse", true)
		elif a == "--enhanced": ProjectSettings.set_setting("rendering/pathtracing/indirect_reuse_enhanced", true)
		elif a.begins_with("--elide="): ProjectSettings.set_setting("rendering/pathtracing/simulated_gas_elision", a.substr(8) != "off")
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 4
	env.pathtracing_max_bounces = 2
	env.pathtracing_denoiser = RenderingServer.PT_DENOISER_NONE
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 150, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var camera := Camera3D.new()
	add_child(camera)
	camera.look_at_from_position(Vector3(0, 3, 16), Vector3(0, 3, 0))
	_box(Vector3(0, -0.5, 0), Vector3(60, 1, 60), Color(0.35, 0.32, 0.28))
	_box(Vector3(0, 5, -6), Vector3(16, 10, 2), Color(0.25, 0.25, 0.27))
	_box(Vector3(3, 1.5, 2), Vector3(1, 3, 1), Color(0.5, 0.2, 0.15))
	var mist: Node3D = ClassDB.instantiate("PhysXWaterMist3D")
	mist.set("source_rate", 4000.0)
	add_child(mist)
	mist.call("advance", 12.0)
	mist.process_mode = Node.PROCESS_MODE_DISABLED # one cloud for every frame
	await get_tree().process_frame
	print("MIST_ONLY densest %.3f" % mist.call("get_max_density"))
	await _still(out)
	if smoke:
		if not ClassDB.class_exists("PhysXFlow3D"):
			print("MIST_ONLY no PhysXFlow3D in this build")
			get_tree().quit(1)
			return
		var flow: Node3D = ClassDB.instantiate("PhysXFlow3D")
		flow.position = Vector3(-4, 0.5, 4)
		add_child(flow)
		var emitter: Node3D = ClassDB.instantiate("PhysXFlowEmitter3D")
		flow.add_child(emitter)
		for i in 90:
			await RenderingServer.frame_post_draw
		await _still(out.get_basename() + "_smoke.png")
	get_tree().quit()


func _still(p_path: String) -> void:
	for i in 8:
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(p_path)
	print("MIST_ONLY saved ", p_path)


func _box(p_at: Vector3, p_size: Vector3, p_color: Color) -> void:
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	var mesh := BoxMesh.new()
	mesh.size = p_size
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = p_at
	add_child(instance)
