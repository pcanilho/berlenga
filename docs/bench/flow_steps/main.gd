extends Node3D
# PhysXFlow3D's cost on slow frames and out of view, and that the gas in view looks the same.
#   --kind=fire|dust|pollen|mist  a camp fire (default); a dust burst; thin pollen over 24 x 24 m of small ground boxes, as
#                            terrain_floor lays them (the emitter box pass's worst case)
#   --max-step=S   PhysXFlow3D.max_step (default 1/30; 0.0166667 is one step per sixtieth of a second, as before)
#   --unseen=S     PhysXFlow3D.unseen_interval (default 0.1; 0 always steps and draws)
#                            mist: ground mist as VegetationMist3D sets it up, a post in it and a walker through it
#   --slow=S       PhysXFlow3D.slow_interval (mist: default 0.1; 0 steps every frame)
#   --wind=M       the mist's wind in m/s (default 1)
#   --motion       prints how much each frame of the last second changes the picture (mean and largest frame-to-frame
#                  difference, 0..255): the same with and without --slow=0, or the gas moves in jerks
#   --pt           path traced
#   --turn         from 2 s to 4 s the camera faces away (dust and pollen: a fire this near still lights the ground, and the mist's low sun throws its shadow there,
#                  in view, so it keeps stepping). PASS when the gas took under half its steps then, drew
#                  nothing, and is drawn again in the first frame back
#   --secs=S       seconds simulated (default 6)
#   --shots=PATH   saves PATH_<n>.png over the last second (six stills), and PATH_mean.png, their mean
# Run with --fixed-fps 10 (a slow frame), 30 or 60:
#   VK_ICD_FILENAMES=.../lvp_icd.json xvfb-run -a godot --path . --rendering-driver vulkan --resolution 480x270 \
#     --fixed-fps 10 -- --kind=fire --shots=/tmp/fire

var args := {}


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var kind: String = args.get("kind", "fire")
	var secs := float(args.get("secs", "6"))
	var cam := Camera3D.new()
	add_child(cam)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, -40, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(80, 80)
	ground.mesh = plane
	add_child(ground)

	var flow := PhysXFlow3D.new()
	add_child(flow)
	if args.has("max-step"):
		flow.max_step = float(args["max-step"])
	if args.has("unseen"):
		flow.unseen_interval = float(args["unseen"])
	if args.has("slow"):
		flow.set("slow_interval", float(args["slow"]))
	var walker: PhysXFlowEmitter3D
	var e := PhysXFlowEmitter3D.new()
	flow.add_child(e)
	e.flow = e.get_path_to(flow)
	match kind:
		"fire":
			flow.cell_size = 0.06
			e.radius = 0.35
			e.position = Vector3(0, 0.4, 0)
			cam.position = Vector3(0, 1.6, 5)
			cam.look_at(Vector3(0, 1.3, 0))
		"dust":
			flow.cell_size = 0.2
			flow.combustion = false
			flow.buoyancy = 0.0
			flow.smoke_buoyancy = -0.3
			flow.smoke_fade = 0.08
			flow.vorticity = 5.0
			flow.emission_strength = 0.0
			flow.smoke_density = 1.5
			e.radius = 0.6
			e.smoke = 4.0
			e.temperature = 0.0
			e.divergence = 6.0
			e.velocity = Vector3(3, 2, 0)
			e.position = Vector3(-2, 1, 0)
			cam.position = Vector3(0, 2.5, 14)
			cam.look_at(Vector3(0, 1.2, 0))
		"pollen":
			flow.cell_size = 0.5
			flow.max_blocks = 512
			flow.combustion = false
			flow.buoyancy = 0.0
			flow.smoke_buoyancy = -0.03
			flow.smoke_fade = 0.05
			flow.vorticity = 3.0
			flow.emission_strength = 0.0
			flow.smoke_density = 0.35
			flow.smoke_color = Color(0.95, 0.84, 0.38)
			e.radius = 2.5
			e.smoke = 1.2
			e.temperature = 0.0
			e.divergence = 0.5
			e.velocity = Vector3(4, 0, 0)
			e.position = Vector3(-6, 4, 0)
			for z in 24:
				for x in 24:
					var b := PhysXFlowEmitter3D.new()
					b.shape = PhysXFlowEmitter3D.SHAPE_BOX
					b.size = Vector3(1.15, 1.0, 1.15)
					b.collision = true
					b.smoke = 0.0
					b.temperature = 0.0
					b.couple_rate = 100.0
					b.reserve_blocks = false
					flow.add_child(b)
					b.flow = b.get_path_to(flow)
					b.position = Vector3(x - 11.5, -0.4 + 0.3 * sin(x * 0.7) * cos(z * 0.5), z - 11.5)
			cam.position = Vector3(0, 5, 26)
			cam.look_at(Vector3(0, 3, 0))
		"mist":
			flow.cell_size = 0.25
			flow.max_blocks = 512
			flow.combustion = false
			flow.buoyancy = 0.0
			flow.smoke_buoyancy = -0.05
			flow.smoke_fade = 0.03
			flow.vorticity = 0.3
			flow.emission_strength = 0.0
			flow.smoke_density = 0.35
			flow.scattering_anisotropy = 0.75
			flow.floor_enabled = true
			if not args.has("slow"):
				flow.set("slow_interval", 0.1) # set by name: older builds run it too
			for z in 4:
				for x in 4:
					var m := e if x + z == 0 else PhysXFlowEmitter3D.new()
					if m != e:
						flow.add_child(m)
						m.flow = m.get_path_to(flow)
					m.shape = PhysXFlowEmitter3D.SHAPE_BOX
					m.size = Vector3(4, 0.8, 4)
					m.smoke = float((x * 3 + z * 5) % 4) / 3.0 # patches with clear ground between them
					m.temperature = 0.0
					m.couple_rate = 0.5
					m.velocity = Vector3(float(args.get("wind", "1")), 0, 0)
					m.position = Vector3(x * 4.0 - 6.0, 0.4, z * 4.0 - 6.0)
			for k in 2:
				var b := PhysXFlowEmitter3D.new()
				b.radius = 0.35
				b.collision = true
				b.smoke = 0.0
				b.temperature = 0.0
				b.couple_rate = 100.0
				b.reserve_blocks = false
				flow.add_child(b)
				b.flow = b.get_path_to(flow)
				b.position = Vector3(-1.5 + 3.0 * k, 0.4, 2)
				var body := MeshInstance3D.new()
				body.mesh = CapsuleMesh.new()
				body.scale = Vector3(0.7, 0.9, 0.7)
				b.add_child(body)
				walker = b
			sun.rotation_degrees = Vector3(-12, 160, 0)
			var dark := StandardMaterial3D.new()
			dark.albedo_color = Color(0.05, 0.06, 0.03)
			ground.material_override = dark
			cam.position = Vector3(0, 1.7, 10)
			cam.look_at(Vector3(0, 0.6, 0))
	env.pathtracing_enabled = args.has("pt")

	for i in 3:
		await get_tree().process_frame # the first frames' delta isn't the fixed one yet
	var fps := roundf(1.0 / get_process_delta_time())
	var home := cam.global_transform
	var last := {}
	var away := {}
	var back_calls := -1
	var ok := true
	var ms := 0.0
	var images: Array[Image] = []
	var previous := PackedByteArray()
	var changes: Array[float] = []
	var frames := int(secs * fps)
	for f in frames:
		var t := f / fps
		if args.has("turn"):
			var facing_away := t >= 2.0 and t < 4.0
			cam.global_transform = home.rotated_local(Vector3.UP, PI) if facing_away else home
		if walker != null:
			walker.position = Vector3(1.5 + 1.2 * sin(t), 0.4, 2)
		await RenderingServer.frame_post_draw
		var s: Dictionary = flow.get_stats()
		ms += float(s.get("step_ms", 0.0))
		if args.has("turn"):
			if f == int(2.0 * fps) + 4:
				away = s
			elif f == int(4.0 * fps) - 1:
				var steps := int(s["steps"]) - int(away["steps"])
				var draws := int(s["scatter_passes"]) - int(away["scatter_passes"])
				var n := f - (int(2.0 * fps) + 4)
				print("away: %d steps and %d draws in %d frames" % [steps, draws, n])
				ok = ok and draws == 0 and (steps * 2 < n or fps < 20.0)
				last = s
			elif f == int(4.0 * fps):
				ok = ok and int(s["scatter_passes"]) > int(last["scatter_passes"])
				print("back: drawn in the first frame: ", int(s["scatter_passes"]) > int(last["scatter_passes"]))
		if args.has("motion") and f >= frames - int(fps):
			var im := get_viewport().get_texture().get_image()
			im.convert(Image.FORMAT_L8)
			var d := im.get_data()
			if not previous.is_empty():
				var total := 0
				for k in d.size():
					total += absi(d[k] - previous[k])
				changes.append(float(total) / d.size())
			previous = d
		if args.has("shots") and f >= frames - int(fps) and (f - (frames - int(fps))) % maxi(int(fps) / 6, 1) == 0:
			images.append(get_viewport().get_texture().get_image())
	if args.has("motion"):
		var sum := 0.0
		for c in changes:
			sum += c
		print("motion: %.3f mean, %.3f largest change a frame over %d frames" % [sum / maxi(changes.size(), 1), changes.max(), changes.size()])
	var st: Dictionary = flow.get_stats()
	print("%s at %.0f fps: grid steps %d, Flow passes a step %.1f, blocks %d, CPU %.2f ms a step" % [kind, fps, int(st["steps"]), float(st.get("passes", 0)) / maxi(int(st["steps"]), 1), int(st.get("active_blocks", -1)), ms / frames])
	if args.has("shots"):
		_save(images, args["shots"])
	if args.has("turn"):
		print("PASS" if ok else "FAIL")
	get_tree().quit(0 if ok else 1)


func _save(p_images: Array[Image], p_path: String) -> void:
	var sum := PackedFloat32Array()
	for i in p_images.size():
		var im := p_images[i]
		im.save_png("%s_%d.png" % [p_path, i])
		im.convert(Image.FORMAT_RGB8)
		var d := im.get_data()
		if sum.is_empty():
			sum.resize(d.size())
		for k in d.size():
			sum[k] += d[k]
	var out := PackedByteArray()
	out.resize(sum.size())
	for k in sum.size():
		out[k] = int(sum[k] / p_images.size() + 0.5)
	Image.create_from_data(p_images[0].get_width(), p_images[0].get_height(), false, Image.FORMAT_RGB8, out).save_png(p_path + "_mean.png")
