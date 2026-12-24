# Dynamic resolution with the engine's own compositor effects on Mobile (docs/ideas/mobile-thermal-scaling.md): lens
# dirt, lens flare, light shafts, a gas and a screen-space fluid, each over the same scene. They read and write the part
# of the buffers a frame is drawn in, so a frame at S of the size (--part=S, with BERLENGA_DYNRES_FORCE=S set) must match
# one from buffers of that size (--native=S); both go through GSR 1. tools/mobile_smoke_compare.py compares the stills.
# Arguments (after --):
#   --shots=a,b,...  none,dirt,flare,shafts,gas,gasshafts,fluid (all by default; the fluid stays once made, so last)
#   --frames=N       frames before the first still (default 45: the gas has to grow); 6 per still after that
#                    (gas on lavapipe needs BERLENGA_LAVAPIPE_FP16=1)
#   --out=PREFIX     stills PREFIX_<shot>.png (default user://dynres_effects)
extends Node3D

var _args := {}
var _nodes := {}

func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var scaled := _arg("part", _arg("native", ""))
	if not scaled.is_empty():
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_GSR
		get_viewport().scaling_3d_scale = 1.0 if _args.has("part") else scaled.to_float()

	var cam := Camera3D.new()
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 1.6, 6), Vector3(0, 1.7, 0))
	var sun := DirectionalLight3D.new() # Low and ahead, behind the posts: flare, shafts and bright sky in the frame.
	add_child(sun)
	sun.look_at_from_position(Vector3(4, 5.5, -20), Vector3(0, 1.5, 6))
	sun.shadow_enabled = true
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var ground := MeshInstance3D.new()
	ground.mesh = PlaneMesh.new()
	ground.mesh.size = Vector2(40, 40)
	add_child(ground)
	var body := StaticBody3D.new() # The fluid lands on it.
	var floor_shape := CollisionShape3D.new()
	floor_shape.shape = BoxShape3D.new()
	floor_shape.shape.size = Vector3(40, 2, 40)
	floor_shape.position.y = -1.0
	body.add_child(floor_shape)
	add_child(body)
	for i in 7:
		var post := MeshInstance3D.new()
		post.mesh = BoxMesh.new()
		post.mesh.size = Vector3(0.35, 4.0, 0.35)
		post.position = Vector3(-3.6 + 1.3 * i, 2.0, -3.0)
		add_child(post)
	var lamp := MeshInstance3D.new()
	lamp.mesh = SphereMesh.new()
	lamp.mesh.radius = 0.2
	lamp.mesh.height = 0.4
	var glowing := StandardMaterial3D.new()
	glowing.emission_enabled = true
	glowing.emission = Color(1.0, 0.7, 0.4)
	glowing.emission_energy_multiplier = 8.0
	lamp.material_override = glowing
	lamp.position = Vector3(-1.8, 1.0, 1.0)
	add_child(lamp)

	var dirt := PhysXLensDirt3D.new()
	var image := Image.create(64, 36, false, Image.FORMAT_RGB8)
	for y in 36:
		for x in 64:
			image.set_pixel(x, y, Color.WHITE * (0.2 + 0.8 * float((x / 8 + y / 6) % 2)))
	dirt.dirt_texture = ImageTexture.create_from_image(image)
	_nodes["dirt"] = dirt
	var flare := PhysXLensFlare3D.new()
	flare.settings = PhysXLensFlareSettings.new()
	flare.settings.threshold = 0.6
	flare.settings.intensity = 6.0
	_nodes["flare"] = flare
	var shafts := PhysXLightShafts3D.new()
	shafts.light = sun.get_path()
	_nodes["shafts"] = shafts

	var wanted := _arg("shots", "none,dirt,flare,shafts,gas,gasshafts,fluid").split(",", false)
	var flow: PhysXFlow3D
	if "gas" in wanted or "gasshafts" in wanted:
		flow = PhysXFlow3D.new()
		add_child(flow)
		flow.cell_size = 0.08
		flow.combustion = false
		flow.buoyancy = 0.0
		flow.emission_strength = 0.0
		flow.smoke_density = 1.5
		var emitter := PhysXFlowEmitter3D.new()
		flow.add_child(emitter)
		emitter.flow = emitter.get_path_to(flow)
		emitter.radius = 0.5
		emitter.smoke = 4.0
		emitter.temperature = 0.0
		emitter.divergence = 6.0
		emitter.velocity = Vector3(1.5, 2, 0)
		emitter.position = Vector3(0.2, 0.8, 0)
	var settle := int(_arg("frames", "45"))
	for i in settle:
		await get_tree().process_frame
		if i == 4: # While the scene runs, as a settings menu does: GSR 1 has to come on with it at 3D scale 1.
			ProjectSettings.set_setting("rendering/scaling_3d/dynamic_resolution", _args.has("part"))
	for shot in wanted:
		for name: String in _nodes:
			var node: Node = _nodes[name]
			var on := shot.ends_with(name)
			if on and node.get_parent() == null:
				add_child(node)
			elif not on and node.get_parent() != null:
				remove_child(node)
		if flow:
			flow.visible = shot.begins_with("gas")
		if shot == "fluid": # Made here: its particles land a little differently each run, which would show in the other shots.
			var fluid := PhysXParticleFluid3D.new()
			fluid.render_mode = PhysXParticleFluid3D.RENDER_MODE_SCREEN_SPACE
			fluid.position = Vector3(-0.6, 0.8, 1.5)
			add_child(fluid)
			for i in settle:
				await get_tree().process_frame
		for i in 6:
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var path := "%s_%s.png" % [_arg("out", "user://dynres_effects"), shot]
		get_viewport().get_texture().get_image().save_png(path)
		print("DYNRES_EFFECTS still %s" % path)
	for name: String in _nodes:
		if _nodes[name].get_parent() == null:
			_nodes[name].free()
	print("DYNRES_EFFECTS done")
	get_tree().quit()
