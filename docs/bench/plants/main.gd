extends Node3D
# PlantGenerator: every preset at three seeds in a row, on a ground plane.
#
# godot --path docs/bench/plants -- [options]
#   --test           checks, print PASS/FAIL, quit
#   --raster         raster only (default path traced)
#   --spp=N          path tracing samples (default 16)
#   --close=P        close view of preset P (index in NAMES)
#   --macro          with --close, one plant from a hand span away
#   --bank           with --close: a row of the preset along the top edge of a 1.2 m undercut step (turf lips, bank
#                    roots grown on a near-vertical face), seen from below the step
#   --low            with --macro: from 2.5 cm above the ground (a mushroom's gills)
#   --notex          without the generated leaf textures
#   --push           with --close: a body stands on the middle plant (bent through the trample field)
#   --still          with --push: the body stands there but the trample field is off (the before shot)
#   --top            with --close: straight down on the middle plant (leaf outlines)
#   --wide           with --close: from 2.5 m, a little above (spreading or lodged plants)
#   --patch          with --close: a stand of the preset, 14 x 10 m on beech litter, from 8 m with the sun from the side
#   --far=D          with --patch: the same view from D metres (distance LODs: stems and petals at their levels)
#   --multimesh      with --patch: the stand as one MultiMesh per variant (as VegetationField3D draws it)
#   --no-instance-state  rendering/gpu_driven/instance_state off: every vertex() works its wind out itself (A/B)
#   --no-mm-cull     rendering/gpu_driven/multimesh_culling off: MultiMeshes draw every instance in every view (A/B)
#   --no-occlusion   rendering/gpu_driven/occlusion_culling off: the motion pass culls MultiMeshes by view only (A/B)
#   --no-mm-lod      rendering/gpu_driven/multimesh_lod off: every MultiMesh instance at the LOD of its nearest point (A/B)
#   --no-mm-ranges   rendering/gpu_driven/multimesh_visibility_range off: near/far cells swap whole, alpha-faded (A/B)
#   --no-clusters    rendering/gpu_driven/cluster_culling off: big meshes drawn whole, not by surviving clusters (A/B)
#   --no-color-occlusion  rendering/gpu_driven/color_pass_occlusion off: the colour pass draws all the prepass drew (A/B)
#   --no-prepass-occlusion  rendering/gpu_driven/prepass_occlusion off: the prepass draws every GPU-culled record in one phase (A/B)
#   --no-visible-record-filter  rendering/gpu_driven/visible_record_filter off: colour and motion passes draw every culled record the prepass drew, seen or not (A/B)
#   --no-color-motion  rendering/gpu_driven/color_pass_motion_vectors off: the depth prepass writes the motion vectors of moving plants, for every record it draws (A/B)
#   --no-shadow-receiver-mask  rendering/gpu_driven/shadow_receiver_mask off: shadow cascades draw every GPU-culled record their frustum holds (A/B)
#   --no-motion-previous-vertex  rendering/gpu_driven/motion_previous_vertex off: the motion pass runs vertex() twice (A/B)
#   --no-cluster-lod rendering/gpu_driven/cluster_lod off: big meshes by their discrete LODs, whole (A/B)
#   --turf           with --close: a 2 x 1.6 m turf of the preset on a 0.2 m grid, from 1.1 m (lawns)
#   --head           with --close: the top of the first plant from 15 cm (flower and seed heads)
#   --wear=W         leaf wear 0..1 (default the generator's 0.5)
#   --wind=x,z       fallback wind for the plants (default none)
#   --rigid[=W]      rigid sway: each plant turns about its root as one body at bend weight W (0.6), no card swing
#                    or flutter (the plant shader's rigid_sway, for path tracing small plants as one transform)
#   --dump=dir       save the baked textures of the first seed as PNGs
#   --seq=N          save N frames in a row as path_000.png... (runs itself with --fixed-fps 30 unless given one)
#   --stand=S        give the litter and seedling presets the leaves of floor stand S (make_floor's FloorStand)
#   --season=F,D     flowering stage for degree days F (base 5 C, from 1 January) on day of year D
#   --day=D          the season of day D from a default WeatherMap3D (flowering, fronds)
#   --burn-age=A     years since the ground burnt, for the burn presets (season burn_age)
#   --browse=B       deer browsing pressure 0..1 (season browse): bitten bramble and raspberry
#   --rooting=A      years since boar rooting (season rooting_age): the rooted sods' stage
#   --mound=A        years since a molehill was thrown up (season mound_age): fresh, crusted, grassing over
#   --taa            temporal anti-aliasing on (and 40 frames to settle): hashed alpha (the webs' silk) resolves
#   --dew=D          dew 0..1 on the spider webs (season dew), in place of a WeatherMap3D's
#   --out=path.png   save the frame

const NAMES := ["dandelion", "plantain", "clover", "fern", "sedge", "daisy", "buttercup", "nettle", "thistle", "yarrow", "dock", "cocksfoot", "timothy", "dry_grass", "leaf_litter", "moss", "bilberry", "bracken", "bramble", "foxglove", "reed", "cattail", "rush", "water_lily", "needle_litter", "twigs", "wood_sorrel", "seedling", "feather_moss", "woodruff", "wood_anemone", "ivy", "heather", "violet", "herb_robert", "knapweed", "scabious", "wild_carrot", "sorrel", "fly_agaric", "cep", "chanterelle", "brittlegill", "clouded_agaric", "honey_fungus", "parsley_fern", "spleenwort", "stonecrop", "saxifrage", "thrift", "marsh_marigold", "meadowsweet", "butterbur", "river_moss", "liverwort", "sphagnum", "cottongrass", "bog_asphodel", "sundew", "marram", "lyme_grass", "sea_holly", "moss_campion", "purple_saxifrage", "mountain_avens", "alpine_sedge", "dwarf_willow", "alpine_toadflax", "glasswort", "cord_grass", "sea_purslane", "sea_aster", "sea_lavender", "sea_kale", "sea_campion", "horned_poppy", "bell_heather", "cross_leaved_heath", "crowberry", "rosemary", "french_lavender", "thyme", "sage_rockrose", "corn_poppy", "cornflower", "mayweed", "cow_parsley", "pincushion_moss", "ground_ivy", "drinn", "desert_annuals", "soil_crust", "fireweed", "fire_moss", "charred_stems", "burnt_tussock", "reindeer_lichen", "raspberry", "grazed_lawn", "rooted_sod", "anthill", "wood_ant_nest", "molehill", "leaf_bank", "cow_pat", "horse_dung", "deer_pellets", "dung_rough", "fairy_ring_mushroom", "sheet_web", "orb_web", "flood_wrack", "turf_lip", "bank_roots", "bank_roots_woody", "hay_bale", "yorkshire_fog", "false_oat_grass", "meadow_foxtail", "tufted_hair_grass", "ox_eye_daisy", "meadow_cranesbill", "red_campion", "esparto", "thatching_grass", "bluebell", "wild_garlic", "bamboo"]
const SEEDS := 3
const STEP := 0.55
var test := false
var raster := false
var spp := 16
var close := -1
var patch := false
var far := 0.0 # --far=D
var multimesh := false
var turf := false
var stand := -1
var out := ""
var macro := false
var bank := false
var low := false
var notex := false
var rigid := -1.0 # --rigid[=W]: the plant shader's rigid_sway at weight W
var dump := ""
var push := false
var still := false
var wear := -1.0
var top := false
var head := false
var wide := false
var seq := 0
var wind := Vector2.ZERO
var season := {}
var burn_age := -1.0
var browse := -1.0
var rooting_age := -1.0 # --rooting=A
var mound_age := -1.0 # --mound=A
var dew := -1.0 # --dew=D
var taa := false # --taa
var n := 0
var fails := 0

# Clips step a fixed time a frame. Shader TIME, wind and physics follow the wall clock otherwise, and a cloud
# frame takes about 20 s, so a clip jitters. With no --fixed-fps or --write-movie given to the engine, the bench
# runs itself again with --fixed-fps N (BENCH_WALL_CLOCK=1 keeps the real-time clock).
func _relaunch_fixed_fps(p_fps: int) -> bool:
	# The engine keeps the arguments it read to itself (OS.get_cmdline_args has none of them): Linux lists them all.
	var pf := FileAccess.open("/proc/self/cmdline", FileAccess.READ)
	var raw := pf.get_buffer(1 << 20) if pf else PackedByteArray()
	if raw.is_empty():
		push_warning("clip on the real-time clock: pass --fixed-fps %d to the engine (before the --)" % p_fps)
		return false
	var cl := PackedStringArray()
	var start := 0
	for i in raw.size():
		if raw[i] == 0:
			cl.append(raw.slice(start, i).get_string_from_utf8())
			start = i + 1
	cl.remove_at(0)
	if cl.has("--fixed-fps") or cl.has("--write-movie") or OS.get_environment("BENCH_WALL_CLOCK") == "1":
		return false
	var full := PackedStringArray(["--fixed-fps", str(p_fps)])
	full.append_array(cl)
	print("clip: running again with --fixed-fps %d" % p_fps)
	var output := []
	var code := OS.execute(OS.get_executable_path(), full, output, true)
	for o in output:
		printraw(o)
	get_tree().quit(code)
	return true

func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
	get_tree().node_added.connect(_rigid_node)
	for a in OS.get_cmdline_user_args():
		if a == "--test": test = true
		elif a == "--raster": raster = true
		elif a.begins_with("--spp="): spp = int(a.substr(6))
		elif a.begins_with("--close="): close = int(a.substr(8))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a == "--macro": macro = true
		elif a == "--bank": bank = true
		elif a == "--low": low = true
		elif a == "--notex": notex = true
		elif a == "--rigid": rigid = 0.6
		elif a.begins_with("--rigid="): rigid = float(a.substr(8))
		elif a.begins_with("--dump="): dump = a.substr(7)
		elif a == "--push": push = true
		elif a == "--still": still = true
		elif a == "--top": top = true
		elif a == "--head": head = true
		elif a == "--wide": wide = true
		elif a == "--patch": patch = true
		elif a.begins_with("--far="): far = float(a.substr(6))
		elif a == "--multimesh": multimesh = true
		elif a == "--no-instance-state": ProjectSettings.set_setting("rendering/gpu_driven/instance_state", false)
		elif a == "--no-mm-cull": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_culling", false)
		elif a == "--no-occlusion": ProjectSettings.set_setting("rendering/gpu_driven/occlusion_culling", false)
		elif a == "--no-mm-lod": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_lod", false)
		elif a == "--no-mm-ranges": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_visibility_range", false)
		elif a == "--no-clusters": ProjectSettings.set_setting("rendering/gpu_driven/cluster_culling", false)
		elif a == "--no-color-occlusion": ProjectSettings.set_setting("rendering/gpu_driven/color_pass_occlusion", false)
		elif a == "--no-prepass-occlusion": ProjectSettings.set_setting("rendering/gpu_driven/prepass_occlusion", false)
		elif a == "--no-visible-record-filter": ProjectSettings.set_setting("rendering/gpu_driven/visible_record_filter", false)
		elif a == "--no-color-motion": ProjectSettings.set_setting("rendering/gpu_driven/color_pass_motion_vectors", false)
		elif a == "--no-shadow-receiver-mask": ProjectSettings.set_setting("rendering/gpu_driven/shadow_receiver_mask", false)
		elif a == "--no-motion-previous-vertex": ProjectSettings.set_setting("rendering/gpu_driven/motion_previous_vertex", false)
		elif a == "--no-cluster-lod": ProjectSettings.set_setting("rendering/gpu_driven/cluster_lod", false)
		elif a == "--turf": turf = true
		elif a.begins_with("--seq="): seq = int(a.substr(6))
		elif a.begins_with("--wear="): wear = float(a.substr(7))
		elif a.begins_with("--stand="): stand = int(a.substr(8))
		elif a.begins_with("--day="):
			var wm := WeatherMap3D.new()
			add_child(wm)
			wm.season_day = int(a.substr(6))
			season = wm.get_season()
		elif a.begins_with("--season="):
			var sv := a.substr(9).split(",")
			season = {"forcing": float(sv[0]), "day_of_year": int(sv[1]) if sv.size() > 1 else 180}
		elif a.begins_with("--burn-age="):
			burn_age = float(a.substr(11))
		elif a.begins_with("--browse="):
			browse = float(a.substr(9))
		elif a.begins_with("--rooting="):
			rooting_age = float(a.substr(10))
		elif a.begins_with("--mound="):
			mound_age = float(a.substr(8))
		elif a == "--taa":
			taa = true
			get_viewport().use_taa = true
		elif a.begins_with("--dew="):
			dew = float(a.substr(6))
		elif a.begins_with("--wind="):
			var w := a.substr(7).split(",")
			wind = Vector2(float(w[0]), float(w[1]))
	if seq > 0 and _relaunch_fixed_fps(30):
		return
	if test:
		_checks()
		get_tree().quit(1 if fails > 0 else 0)
		return
	var gen := PlantGenerator.new()
	if bank:
		gen.bank_face = deg_to_rad(88.0) # Bank roots: on the step's cut face.
	gen.textures = not notex
	if wear >= 0.0:
		gen.leaf_wear = wear
	if stand >= 0:
		gen.litter_leaves = PlantGenerator.stand_litter_leaves(stand)
	if burn_age >= 0.0:
		season["burn_age"] = burn_age
	if browse >= 0.0:
		season["browse"] = browse
	if rooting_age >= 0.0:
		season["rooting_age"] = rooting_age
	if mound_age >= 0.0:
		season["mound_age"] = mound_age
	if dew >= 0.0:
		season["dew"] = dew
	gen.season = season
	for p in NAMES.size():
		if close >= 0 and p != close:
			continue
		gen.preset = p
		gen.apply_preset_colors()
		for s in SEEDS:
			gen.seed = s
			var mi := MeshInstance3D.new()
			mi.mesh = gen.generate()
			if dump != "" and s == 0:
				for si in mi.mesh.get_surface_count():
					var mat := mi.mesh.surface_get_material(si) as ShaderMaterial
					if mat and mat.get_shader_parameter("albedo_tex"):
						(mat.get_shader_parameter("albedo_tex") as Texture2D).get_image().save_png("%s/%s_%d_albedo.png" % [dump, NAMES[p], si])
						(mat.get_shader_parameter("normal_tex") as Texture2D).get_image().save_png("%s/%s_%d_normal.png" % [dump, NAMES[p], si])
						(mat.get_shader_parameter("backlight_tex") as Texture2D).get_image().save_png("%s/%s_%d_back.png" % [dump, NAMES[p], si])
			if macro and s != 0:
				mi.free()
				continue
			mi.position = Vector3((p % 9) * STEP, 0, (s + (p / 9) * 3.4) * STEP) if close < 0 else Vector3((s - 1) * 0.36, 0, 0)
			if close >= 0 and bank:
				mi.position = Vector3(0, 0, (s - 1) * 1.1) # Along the edge (+Z), +X out over the drop.
			add_child(mi)
	if close >= 0 and turf:
		# A turf: the preset close-set as a sward, every cell a different seed and turn.
		for ch in get_children():
			if ch is MeshInstance3D:
				ch.free()
		var tv: Array[Mesh] = []
		gen.preset = close
		gen.apply_preset_colors()
		for s in 6:
			gen.seed = 20 + s
			tv.push_back(gen.generate())
		var trng := RandomNumberGenerator.new()
		trng.seed = 5
		for gz in range(-9, 3):
			for gx in range(-7, 8):
				var tm := MeshInstance3D.new()
				tm.mesh = tv[trng.randi() % tv.size()]
				tm.position = Vector3(gx * 0.2 + trng.randf_range(-0.05, 0.05), 0, gz * 0.2 + trng.randf_range(-0.05, 0.05))
				tm.rotation.y = trng.randf() * TAU
				add_child(tm)
	if close >= 0 and patch:
		# A stand: eight variants on a jittered 0.45 m grid, thinning at the edges, over leaf litter.
		for ch in get_children():
			if ch is MeshInstance3D:
				ch.free()
		var variants: Array[Mesh] = []
		gen.preset = close
		gen.apply_preset_colors()
		for s in 8:
			gen.seed = 10 + s
			variants.push_back(gen.generate())
		var litter: Array[Mesh] = []
		var lg := PlantGenerator.new()
		lg.textures = not notex
		lg.preset = PlantGenerator.PRESET_LEAF_LITTER
		lg.apply_preset_colors()
		lg.litter_leaves = PlantGenerator.stand_litter_leaves(PlantGenerator.FLOOR_BEECH)
		for s in 3:
			lg.seed = s
			litter.push_back(lg.generate())
		var rng := RandomNumberGenerator.new()
		rng.seed = 7
		var mm_xforms := []
		for vi in variants.size():
			mm_xforms.push_back([])
		for gz in range(-34, 9):
			for gx in range(-18, 19):
				var p := Vector3(gx * 0.45 + rng.randf_range(-0.18, 0.18), 0, gz * 0.45 + rng.randf_range(-0.18, 0.18))
				for k in 2:
					var lm := MeshInstance3D.new()
					lm.mesh = litter[rng.randi() % litter.size()]
					lm.position = Vector3(gx * 0.45 + rng.randf_range(-0.22, 0.22), 0, gz * 0.45 + rng.randf_range(-0.22, 0.22))
					lm.rotation.y = rng.randf() * TAU
					add_child(lm)
				var edge := maxf(absf(p.x) / 7.5, absf(p.z + 6.0) / 9.0)
				if edge > 1.0 or rng.randf() < smoothstep(0.7, 1.0, edge):
					continue
				var vi := rng.randi() % variants.size()
				var xf := Transform3D(Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.85, 1.15)), p)
				if multimesh:
					mm_xforms[vi].push_back(xf)
					continue
				var mi := MeshInstance3D.new()
				mi.mesh = variants[vi]
				mi.transform = xf
				add_child(mi)
		for vi in mm_xforms.size():
			if mm_xforms[vi].is_empty():
				continue
			var mm := MultiMesh.new()
			mm.transform_format = MultiMesh.TRANSFORM_3D
			mm.mesh = variants[vi]
			mm.instance_count = mm_xforms[vi].size()
			for k in mm_xforms[vi].size():
				mm.set_instance_transform(k, mm_xforms[vi][k])
			var mmi := MultiMeshInstance3D.new()
			mmi.multimesh = mm
			add_child(mmi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60) if patch else Vector2(14, 12)
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.22, 0.16, 0.1) if patch else Color(0.3, 0.25, 0.18) # Patch: the beech litter's brown.
	gm.roughness = 0.95
	pm.material = gm
	ground.mesh = pm
	ground.position = Vector3(0, 0, -15) if patch else Vector3(2.2, 0, 1.9)
	add_child(ground)
	if bank:
		# The step: the top behind x = 0, the foot 1.2 m down in front, the face cut back 8 to 20 cm under the lip.
		pm.size = Vector2(7, 12)
		ground.position = Vector3(-3.5, 0, 0)
		var low_g := MeshInstance3D.new()
		var lp := PlaneMesh.new()
		lp.size = Vector2(7, 12)
		lp.material = gm
		low_g.mesh = lp
		low_g.position = Vector3(3.5, -1.2, 0)
		add_child(low_g)
		var face := MeshInstance3D.new()
		var fb := BoxMesh.new()
		fb.size = Vector3(1.0, 1.2, 12)
		fb.material = gm
		face.mesh = fb
		face.position = Vector3(-0.58, -0.6, 0)
		if NAMES[close].begins_with("bank_roots"):
			face.position.x = -0.5 # Bank roots: on a face cut straight down from the edge.
		add_child(face)
	var env := Environment.new()
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.pathtracing_enabled = not raster
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 3
	env.pathtracing_sky_shader_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-30, 80, 0) if patch else Vector3(-40, 150, 0) # Patch: from the right of the view.
	sun.shadow_enabled = true
	if close >= 0:
		# Close views: the shadow map over the few metres in view, so plant shadows are sharp and not
		# soft blobs from the default 100 m cascades.
		sun.directional_shadow_max_distance = (max(20.0, far + 12.0) if patch else 12.0)
		sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS
		if macro:
			# A hand span away: the map over 2 m and a small normal bias, so a stalk's shadow starts
			# at its foot instead of a few centimetres off (peter-panning at the default bias).
			sun.directional_shadow_max_distance = 2.0
			sun.shadow_normal_bias = 0.3
			sun.shadow_bias = 0.02
	sun.light_energy = 2.0
	add_child(sun)
	if push or wind != Vector2.ZERO:
		# A sparse grass field: it runs the trample field and publishes the wind the plants read.
		var g := GrassField3D.new()
		g.density = 0.1
		g.radius = 4.0
		g.fallback_wind = wind
		g.trample_enabled = push and not still
		g.trample_size = 8.0
		add_child(g)
		if push:
			# A boot-sized capsule standing on the middle plant.
			var body := MeshInstance3D.new()
			var cap := CapsuleMesh.new()
			cap.radius = 0.06
			cap.height = 0.3
			body.mesh = cap
			body.set_meta("trample_radius", 0.22)
			body.add_to_group("grass_trample")
			add_child(body)
			body.position = Vector3(0, 0.15, 0)
	var cam := Camera3D.new()
	cam.fov = 40
	add_child(cam)
	if close >= 0 and bank:
		cam.fov = 45
		cam.position = Vector3(2.4, -0.55, 1.9)
		cam.look_at(Vector3(0.0, -0.3, 0.2))
	elif close >= 0 and macro:
		var bb: AABB = (get_child(0) as MeshInstance3D).get_aabb()
		var c: Vector3 = (get_child(0) as Node3D).position + bb.get_center()
		cam.fov = 30
		if bb.size.y < 0.4:
			# Low plants framed near the ground; anything taller than a hand span (a fly agaric)
			# from far enough for the whole height to fit the 30 degree view.
			c.y = min(c.y, max(0.06, bb.size.y * 0.5))
			var reach: float = max(0.22, max(max(bb.size.x, bb.size.z) * 0.9, bb.size.y * 2.0))
			cam.position = c + Vector3(0, max(0.12, bb.size.y * 0.5), reach)
		else:
			# Tall plants: the whole plant, from a little above.
			var span: float = max(bb.size.y, max(bb.size.x, bb.size.z))
			cam.position = c + Vector3(0, span * 0.35, span * 1.9)
		if low:
			c = (get_child(0) as Node3D).position + bb.get_center()
			c.y = (get_child(0) as Node3D).position.y + bb.position.y + bb.size.y * 0.7
			cam.position = Vector3(c.x, 0.025, c.z + max(0.2, max(max(bb.size.x, bb.size.z) * 1.6, bb.size.y * 1.8)))
		cam.look_at(c)
	elif close >= 0 and turf:
		cam.position = Vector3(0, 0.55, 0.95)
		cam.look_at(Vector3(0, 0.0, -0.35))
	elif close >= 0 and patch:
		cam.position = Vector3(0, 3.3, 7.5)
		if far > 0.0:
			cam.position = Vector3(0, 0.2, -0.5) + (cam.position - Vector3(0, 0.2, -0.5)).normalized() * far
		cam.look_at(Vector3(0, 0.2, -0.5))
	elif close >= 0 and wide:
		cam.position = Vector3(0, 1.3, 2.4)
		cam.look_at(Vector3(0, 0.2, 0))
	elif close >= 0 and head:
		# The highest vertex of the first plant and what is near it: a flower or seed head.
		var mi0 := get_child(0) as MeshInstance3D
		var best := Vector3(0, -1, 0)
		for si in mi0.mesh.get_surface_count():
			for v in mi0.mesh.surface_get_arrays(si)[Mesh.ARRAY_VERTEX]:
				if v.y > best.y:
					best = v
		best += mi0.position - Vector3(0, 0.015, 0)
		cam.fov = 30
		cam.position = best + Vector3(0, 0.03, 0.15)
		cam.look_at(best)
	elif close >= 0 and top:
		cam.position = Vector3(0, 0.75, 0.001)
		cam.look_at(Vector3(0, 0, 0))
	elif close >= 0 and push:
		# From above and further back: the pushed plant and its neighbours.
		cam.position = Vector3(0, 1.5, 1.7)
		cam.look_at(Vector3(0, 0.15, 0))
	elif close >= 0:
		# Tall plants (meadow flowers, nettles): back off to the tallest of the three.
		var h := 0.0
		for ch in get_children():
			if ch is MeshInstance3D and ch.mesh:
				h = maxf(h, (ch as MeshInstance3D).get_aabb().end.y)
		if h > 0.45:
			cam.position = Vector3(0, h * 0.75, h * 1.55)
			cam.look_at(Vector3(0, h * 0.42, 0))
		else:
			cam.position = Vector3(0, 0.42, 0.85)
			cam.look_at(Vector3(0, 0.1, 0))
	else:
		cam.position = Vector3(2.2, 2.3, 5.9)
		cam.look_at(Vector3(2.2, 0.1, 1.8))

func _check(label: String, ok: bool, value) -> void:
	print("%s %s: %s" % ["PASS" if ok else "FAIL", label, str(value)])
	if not ok:
		fails += 1

func _tris(m: Mesh) -> int:
	var t := 0
	for s in m.get_surface_count():
		t += m.surface_get_arrays(s)[Mesh.ARRAY_INDEX].size() / 3
	return t

# The box of what a plant draws close by: the triangles of its surfaces at full detail, its parts' too. get_aabb() also
# holds the wider cards that stand in for several leaves at a distance.
func _box(m: Mesh) -> AABB:
	var b := AABB()
	var none := true
	var drawn: Array = [[m, [Transform3D()]]]
	for mm: MultiMesh in (m as ArrayMesh).parts:
		var at := []
		for i in mm.instance_count:
			at.append(mm.get_instance_transform(i))
		drawn.append([mm.mesh, at])
	for d in drawn:
		var points := PackedVector3Array()
		for s in (d[0] as Mesh).get_surface_count():
			var a: Array = (d[0] as Mesh).surface_get_arrays(s)
			var v: PackedVector3Array = a[Mesh.ARRAY_VERTEX]
			var seen := PackedByteArray()
			seen.resize(v.size())
			for q: int in a[Mesh.ARRAY_INDEX]:
				if seen[q] == 0:
					seen[q] = 1
					points.append(v[q])
		if points.is_empty():
			continue
		for t: Transform3D in d[1]:
			for q in points:
				var w := t * q
				b = AABB(w, Vector3()) if none else b.expand(w)
				none = false
	return b

func _checks() -> void:
	# Climber leaves for the trees' vines: single leaves in XZ, base at the origin, +Z, 1 m long.
	var widths := {}
	for c in [PlantGenerator.CLIMBER_IVY, PlantGenerator.CLIMBER_CLEMATIS, PlantGenerator.CLIMBER_HONEYSUCKLE, PlantGenerator.CLIMBER_IVY_ADULT]:
		var leaves := PlantGenerator.make_climber_leaves(c, 4)
		var ok := leaves.size() == 4
		var box := AABB()
		for lm in leaves:
			var a: AABB = _box(lm)
			box = a if box.size == Vector3() else box.merge(a)
			ok = ok and lm.surface_get_material(0) is ShaderMaterial
		ok = ok and box.position.z > -0.02 and box.end.z > 0.85 and box.end.z < 1.1 and absf(box.position.y) < 0.3 and box.end.y < 0.3
		_check("climber leaves %d: four flat leaves along +Z, 1 m" % c, ok, box)
		widths[c] = box.size.x
	# Adult ivy: unlobed and narrower than the broad, lobed juvenile leaf.
	_check("adult ivy leaves narrower than the juvenile ones", widths[PlantGenerator.CLIMBER_IVY_ADULT] < widths[PlantGenerator.CLIMBER_IVY] * 0.8, [widths[PlantGenerator.CLIMBER_IVY_ADULT], widths[PlantGenerator.CLIMBER_IVY]])
	# Seedlings of a stand's trees: every leaf kind builds a small plant (oak lobed, sycamore palmate, ash pinnate).
	for st in [PlantGenerator.FLOOR_BEECH, PlantGenerator.FLOOR_OAK_MIXED, PlantGenerator.FLOOR_NORTHERN_HARDWOOD]:
		var sg := PlantGenerator.new()
		sg.preset = PlantGenerator.PRESET_SEEDLING
		sg.litter_leaves = PlantGenerator.stand_litter_leaves(st)
		var ok := true
		var tris := 0
		for sd in 6:
			sg.seed = sd
			var sm := sg.generate()
			tris = maxi(tris, _tris(sm))
			ok = ok and sm.get_surface_count() > 0 and _box(sm).size.y > 0.03 and _box(sm).size.y < 1.0
		_check("stand %d seedlings" % st, ok and tris < 6000, tris)
	var gen := PlantGenerator.new()
	if wear >= 0.0:
		gen.leaf_wear = wear
	for p in NAMES.size():
		gen.preset = p
		gen.seed = 1
		var t0 := Time.get_ticks_usec()
		var m := gen.generate()
		var ms := (Time.get_ticks_usec() - t0) / 1000.0
		var aabb := _box(m)
		var again := gen.generate()
		gen.seed = 2
		var other := gen.generate()
		print("PLANT %s tris=%d height=%.2f width=%.2f ms=%.2f surfaces=%d" % [NAMES[p], _tris(m), aabb.end.y, max(aabb.size.x, aabb.size.z), ms, m.get_surface_count()])
		_check(NAMES[p] + " has geometry", _tris(m) > 50, _tris(m))
		# Bank roots lie on the face below the edge the mesh stands on: wholly under it, the woody ones down to 1 m.
		var on_face: bool = NAMES[p].begins_with("bank_roots")
		# Bamboo is a tall grass: culms 5.5 to 9 m, the arching top and branches spread a few metres.
		var top_max := 11.0 if NAMES[p] == "bamboo" else 3.0
		var wide_max := 4.0 if NAMES[p] == "bamboo" else 3.0
		_check(NAMES[p] + " plausible size", (aabb.end.y > -0.5 if on_face else aabb.end.y > 0.005) and aabb.end.y < top_max and aabb.size.x < wide_max, aabb)
		# A sod lip hangs over a drop: its cut face and roots go down past the edge it stands on.
		_check(NAMES[p] + " grows from the ground", aabb.position.y > (-1.05 if on_face else (-0.75 if NAMES[p] == "turf_lip" else -0.08)), aabb.position.y)
		var frame := _tangents_follow_uv(m)
		_check(NAMES[p] + " normal maps follow the leaves", frame.x > 0.6 and frame.y > 0.6, frame)
		_check(NAMES[p] + " same seed, same plant", _tris(again) == _tris(m) and _box(again) == aabb, _tris(again))
		_check(NAMES[p] + " other seed, other plant", _box(other) != aabb, _box(other))
	# Forest floor sets per stand type: species with meshes, placed by shade or by water.
	for st in PlantGenerator.FLOOR_MAX:
		var set := PlantGenerator.make_floor(st, 1, false)
		var ok := set.size() >= 6
		for sp in set:
			ok = ok and (sp as PlantSpecies).meshes.size() == 1 and ((sp as PlantSpecies).get_rule_range(PlantSpecies.RULE_SHADE) != Vector2(0, 1) or (sp as PlantSpecies).get_rule_range(PlantSpecies.RULE_LITTER) != Vector2(0, 1) or (sp as PlantSpecies).get_rule_range(PlantSpecies.RULE_WATER_DISTANCE).y < 100.0 or (sp as PlantSpecies).deadwood_rule != PlantSpecies.DEADWOOD_AVOID)
		_check("floor set %d" % st, ok, set.size())
	_mushroom_checks()
	_stone_checks()
	_bank_checks()
	_bog_checks()
	_dune_checks()
	_alpine_checks()
	_saltmarsh_checks()
	_margin_checks()
	_heath_checks()
	_scrub_checks()
	_bloom_checks()
	_make_sets_check()
	_flowering_grass_checks()
	_drought_cure_checks()
	print("PLANTS_RESULT ", "PASS" if fails == 0 else "FAIL (%d)" % fails)

# Plants between stones (docs/ideas/vegetation.md): sizes from the floras, and the stand sets keep
# their crevice plants to the gaps.
# PlantGenerator.make_sets: species sets made at once on the worker threads are the same, resource for resource
# (mesh arrays, materials' parameters, textures' pixels, species' properties and metas), as made one after another.
var _fp_seen := {}
func _fp(v) -> String:
	if v is Object:
		if v == null:
			return "null"
		if _fp_seen.has(v):
			return "@" + str(_fp_seen[v])
		_fp_seen[v] = _fp_seen.size()
		var o: Object = v
		var parts := [o.get_class()]
		if o is Texture2D:
			var img: Image = (o as Texture2D).get_image()
			parts.append("none" if img == null else str(img.get_size()) + ":" + str(img.get_format()) + ":" + img.get_data().hex_encode().md5_text())
			return "|".join(parts)
		if o is Shader:
			return "Shader|" + (o as Shader).code.md5_text()
		if o is ArrayMesh:
			for s in (o as ArrayMesh).get_surface_count():
				parts.append(var_to_bytes((o as ArrayMesh).surface_get_arrays(s)).hex_encode().md5_text())
				parts.append(_fp((o as ArrayMesh).surface_get_material(s)))
		if o is ShaderMaterial and (o as ShaderMaterial).shader:
			for u in (o as ShaderMaterial).shader.get_shader_uniform_list():
				parts.append(u["name"] + "=" + _fp((o as ShaderMaterial).get_shader_parameter(u["name"])))
		for p in o.get_property_list():
			if p["usage"] & PROPERTY_USAGE_STORAGE and p["name"] != "script":
				parts.append(p["name"] + "=" + _fp(o.get(p["name"])))
		for k in o.get_meta_list():
			parts.append("meta:" + k + "=" + _fp(o.get_meta(k)))
		return "|".join(parts).md5_text()
	if v is Array:
		var a := []
		for e in v:
			a.append(_fp(e))
		return "[" + ",".join(a) + "]"
	if v is Dictionary:
		var a := []
		for k in v:
			a.append(str(k) + ":" + _fp(v[k]))
		return "{" + ",".join(a) + "}"
	return var_to_str(v).md5_text()

# Flowering grass heads (docs/ideas/vegetation.md, "Flowering grass heads"): Yorkshire fog in a soft
# purple-pink head from late May, grey-pink seed heads in August, leaf tufts only in March and none
# after the end of the season; the meadow set tints the far shell only while heads stand.
# Summer drought curing (docs/ideas/vegetation.md, "Drought curing"): open-ground grasses cure to straw
# and forbs brown as the soil dries; wet soil, a frozen winter and the evergreen shrubs stay green; the
# generated grass's leaves carry the cure in their vertex alpha (the shader's dead tissue).
func _drought_cure_checks() -> void:
	var P := PlantGenerator
	var dry := {"soil_moisture": 0.01, "temperature": 24.0, "day_of_year": 201, "forcing": 1500.0}
	var wet := {"soil_moisture": 0.6, "temperature": 18.0, "day_of_year": 201, "forcing": 1500.0}
	var frozen := {"soil_moisture": 0.05, "temperature": -6.0, "day_of_year": 20, "forcing": 0.0}
	var grass_dry: float = P.get_drought_cure(P.PRESET_COCKSFOOT, dry)
	var forb_dry: float = P.get_drought_cure(P.PRESET_DANDELION, dry)
	var deep_dry: float = P.get_drought_cure(P.PRESET_DOCK, dry)
	_check("drought: grass cures to straw, forbs brown, deep roots least", grass_dry > 0.5 and grass_dry < 0.7 and forb_dry > grass_dry and deep_dry < grass_dry and deep_dry > 0.2, [grass_dry, forb_dry, deep_dry])
	var keep := [P.get_drought_cure(P.PRESET_COCKSFOOT, wet), P.get_drought_cure(P.PRESET_COCKSFOOT, frozen), P.get_drought_cure(P.PRESET_ROSEMARY, dry), P.get_drought_cure(P.PRESET_REED, dry), P.get_drought_cure(P.PRESET_COCKSFOOT, {})]
	_check("drought: wet soil, frozen winter, evergreen shrubs, wet-ground plants and no season stay green", keep.max() == 0.0, keep)
	var alphas := []
	for season in [wet, dry]:
		var g := PlantGenerator.new()
		g.preset = P.PRESET_COCKSFOOT
		g.apply_preset_colors()
		g.set_season(season)
		var m := g.generate()
		var cols: PackedColorArray = m.surface_get_arrays(0)[Mesh.ARRAY_COLOR]
		var a := 0.0
		for c in cols:
			a += c.a
		alphas.append(a / max(cols.size(), 1))
	_check("drought: the cured grass's leaves carry it (mean leaf alpha wet vs dry)", alphas[1] < alphas[0] - 0.3, alphas)

func _flowering_grass_checks() -> void:
	var P := PlantGenerator
	var g := PlantGenerator.new()
	g.preset = P.PRESET_YORKSHIRE_FOG
	g.apply_preset_colors()
	var stages := {"march": {"forcing": 120.0, "day_of_year": 80}, "june": {"forcing": 700.0, "day_of_year": 175}, "august": {"forcing": 1500.0, "day_of_year": 230}}
	var petals := {}
	var ok := true
	var info := []
	for k in stages:
		var sum := 0
		for sd in 6:
			g.seed = sd
			var st: Dictionary = stages[k].duplicate()
			st["senescence"] = 0.0
			g.season = st
			var m := g.generate()
			var bb := _box(m)
			sum += _surface_tris(m, "petal")
			ok = ok and bb.end.y < 1.15 and _tris(m) < 40000
			info.append([k, snappedf(bb.end.y, 0.01), _tris(m)])
		petals[k] = sum
	_check("yorkshire_fog: under 1.1 m, under 40k triangles", ok, info)
	_check("yorkshire_fog: heads in June and August, none in March", petals["june"] > 2000 and petals["august"] > 500 and petals["march"] == 0, petals)
	var set := P.make_flowering_grasses(2, false, {"forcing": 700.0, "day_of_year": 175, "senescence": 0.0})
	var bare := P.make_flowering_grasses(2, false, {"forcing": 120.0, "day_of_year": 80, "senescence": 0.0})
	var s0 := set[0] as PlantSpecies
	var b0 := bare[0] as PlantSpecies
	_check("flowering grass set: tagged, far tint while headed, none in March", set.size() >= 1 and s0.has_meta("flowering_grass") and s0.far_color.a > 0.0 and b0.far_color.a == 0.0, [set.size(), s0.far_color, b0.far_color])
	# The tall meadow grasses (docs/ideas/vegetation.md, "Tall meadow heads"): heights from Stace (with the scale range
	# up to 1.2), headed in their months, under 60k triangles a plant; none headed before (the hair-grass keeps last
	# year's, checked below).
	var talls := {P.PRESET_FALSE_OAT_GRASS: [0.75, 1.8, {"forcing": 1100.0, "day_of_year": 190}, {"forcing": 200.0, "day_of_year": 110}],
			P.PRESET_MEADOW_FOXTAIL: [0.4, 1.1, {"forcing": 400.0, "day_of_year": 140}, {"forcing": 60.0, "day_of_year": 60}],
			P.PRESET_TUFTED_HAIR_GRASS: [0.55, 1.6, {"forcing": 1000.0, "day_of_year": 185}, {"forcing": 200.0, "day_of_year": 110}]}
	for p in talls:
		var tg := PlantGenerator.new()
		tg.preset = p
		tg.apply_preset_colors()
		var tok := true
		var tinfo := []
		var heads := 0
		var early := 0
		for sd in 4:
			tg.seed = sd
			var st: Dictionary = talls[p][2].duplicate()
			st["senescence"] = 0.0
			tg.season = st
			var m := tg.generate()
			var top := _box(m).end.y
			heads += _surface_tris(m, "petal")
			tok = tok and top > talls[p][0] * 0.8 and top < talls[p][1] / 1.2 and _tris(m) < 60000
			tinfo.append([snappedf(top, 0.01), _tris(m)])
			var st2: Dictionary = talls[p][3].duplicate()
			st2["senescence"] = 0.0
			tg.season = st2
			early += _surface_tris(tg.generate(), "petal")
		_check("%s: headed %.2f to %.2f m tall in its month, under 60k triangles, no heads before" % [NAMES[p], talls[p][0], talls[p][1]], tok and heads > 1000 and (early == 0 or p == P.PRESET_TUFTED_HAIR_GRASS), [tinfo, heads, early])
	var winter: Dictionary = {"forcing": 0.0, "day_of_year": 20, "senescence": 0.0}
	var hg := PlantGenerator.new()
	hg.preset = P.PRESET_TUFTED_HAIR_GRASS
	hg.apply_preset_colors()
	hg.season = winter
	_check("tufted_hair_grass: last year's panicles stand into winter", _surface_tris(hg.generate(), "petal") > 0, "")
	_check("flowering grass set: the fog, the three tall grasses and the three tall flowers, each tagged", set.size() == 7 and set.all(func(x): return x.has_meta("flowering_grass")), set.size())
	# The tall meadow flowers: heights from Stace (with the scale range up to 1.2), flowers in their month, none in March.
	var forbs := {P.PRESET_OX_EYE_DAISY: [0.25, 1.0, {"forcing": 600.0, "day_of_year": 160}],
			P.PRESET_MEADOW_CRANESBILL: [0.3, 1.0, {"forcing": 1100.0, "day_of_year": 190}],
			P.PRESET_RED_CAMPION: [0.3, 1.0, {"forcing": 450.0, "day_of_year": 145}],
			P.PRESET_BLUEBELL: [0.18, 0.55, {"forcing": 300.0, "day_of_year": 120}],
			P.PRESET_WILD_GARLIC: [0.12, 0.5, {"forcing": 380.0, "day_of_year": 130}]}
	for p in forbs:
		var fg := PlantGenerator.new()
		fg.preset = p
		fg.apply_preset_colors()
		var fok := true
		var finfo := []
		var petals_in := 0
		var petals_march := 0
		for sd in 4:
			fg.seed = sd
			var st: Dictionary = forbs[p][2].duplicate()
			st["senescence"] = 0.0
			fg.season = st
			var m := fg.generate()
			var top := _box(m).end.y
			petals_in += _surface_tris(m, "petal")
			fok = fok and top < forbs[p][1] / 1.2 and _tris(m) < 40000
			finfo.append([snappedf(top, 0.01), _tris(m)])
			fg.season = {"forcing": 60.0, "day_of_year": 75, "senescence": 0.0}
			petals_march += _surface_tris(fg.generate(), "petal")
		var tallest: float = finfo.map(func(x): return x[0]).max()
		_check("%s: flowering stems to %.2f m (over %.2f) in its month, under 40k triangles, no flowers in March" % [NAMES[p], forbs[p][1], forbs[p][0]], fok and tallest > forbs[p][0] and petals_in > 200 and petals_march == 0, [finfo, petals_in, petals_march])

	# Dry tussocks over the cured cover: esparto in its spring heads, thatching grass in summer; heights and spread from
	# the floras (scale up to 1.3), under 60k triangles; the set keeps to summer-dry climates (under 1000 mm).
	var drys := {P.PRESET_ESPARTO: [0.6, 1.5, 0.35, 1.6, {"forcing": 420.0, "day_of_year": 105}],
			P.PRESET_THATCHING_GRASS: [0.35, 1.3, 0.2, 1.0, {"forcing": 1000.0, "day_of_year": 175}]}
	for p in drys:
		var dg := PlantGenerator.new()
		dg.preset = p
		dg.apply_preset_colors()
		var dok := true
		var dinfo := []
		var dheads := 0
		for sd in 4:
			dg.seed = sd
			var st: Dictionary = drys[p][4].duplicate()
			st["senescence"] = 0.0
			dg.season = st
			var m := dg.generate()
			var ab := _box(m)
			var wide := maxf(ab.size.x, ab.size.z)
			dheads += _surface_tris(m, "petal")
			dok = dok and ab.end.y < drys[p][1] / 1.3 and wide > drys[p][2] and wide < drys[p][3] and _tris(m) < 60000
			dinfo.append([snappedf(ab.end.y, 0.01), snappedf(wide, 0.01), _tris(m)])
		var dtall: float = dinfo.map(func(x): return x[0]).max()
		_check("%s: heads to %.2f m (over %.2f), %.2f to %.2f m across, under 60k triangles" % [NAMES[p], drys[p][1], drys[p][0], drys[p][2], drys[p][3]], dok and dtall > drys[p][0] and dheads > 500, [dinfo, dheads])
	var dset: Array = PlantGenerator.make_dry_tussocks(1, false, {})
	_check("dry tussock set: esparto and thatching grass, tagged, only where under 1000 mm of rain", dset.size() == 2 and dset.all(func(x): return x.has_meta("dry_tussock") and x.get_rule_range(PlantSpecies.RULE_PRECIPITATION).y < 1000.0), dset.size())

func _make_sets_check() -> void:
	if not ClassDB.class_has_method("PlantGenerator", "make_sets"):
		return
	var calls := [["variants", PlantGenerator.PRESET_DAISY, 3], ["make_heath", [PlantGenerator.HEATH_DRY, 2]],
			["make_scrub", [PlantGenerator.SCRUB_GARRIGUE, 2]], ["make_stones", [PlantGenerator.STONES_SCREE, 2]],
			["make_floor", [PlantGenerator.FLOOR_BEECH, 2]]]
	var res := []
	var ms := []
	for parallel in [false, true]:
		PlantGenerator.set_parallel_sets(parallel)
		var t := Time.get_ticks_msec()
		var got: Array = PlantGenerator.make_sets(calls)
		ms.append(Time.get_ticks_msec() - t)
		_fp_seen.clear()
		res.append(_fp(got))
	PlantGenerator.set_parallel_sets(true)
	_check("make_sets: species sets made at once on the workers are the same as one after another (ms serial, parallel)", res[0] == res[1] and res[0].length() > 100, ms)

func _stone_checks() -> void:
	var P := PlantGenerator
	# Height range and the most width.
	var sizes := {P.PRESET_PARSLEY_FERN: [0.06, 0.4, 0.6], P.PRESET_SPLEENWORT: [0.01, 0.15, 0.4], P.PRESET_STONECROP: [0.01, 0.1, 0.25], P.PRESET_SAXIFRAGE: [0.02, 0.25, 0.3], P.PRESET_THRIFT: [0.03, 0.35, 0.3]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		var ok := true
		var info := []
		for sd in 4:
			g.seed = sd
			var m := g.generate()
			var bb := _box(m)
			ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 20000
			info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.0f to %.0f cm tall, under %.0f cm across, under 20k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	for st in P.STONES_MAX:
		var set := P.make_stones(st, 1, false)
		var gaps := 0
		var ok := set.size() >= 3
		for sp in set:
			ok = ok and (sp as PlantSpecies).meshes.size() == 1 and (sp as PlantSpecies).has_meta("stones")
			if (sp as PlantSpecies).stone_gap >= 1.0:
				gaps += 1
		_check("stone set %d: species with meshes, crevice plants kept to the gaps" % st, ok and gaps >= 2, [set.size(), gaps])

# Waterside and wet-stone plants (docs/ideas/vegetation.md): sizes from the floras in midsummer,
# the spring look (butterbur flowers before its leaves), the bank sets.
func _bank_checks() -> void:
	var P := PlantGenerator
	var summer := {"forcing": 1000.0, "day_of_year": 190, "senescence": 0.0}
	# Height range and the most width, in July.
	var sizes := {P.PRESET_MARSH_MARIGOLD: [0.06, 0.5, 0.7], P.PRESET_MEADOWSWEET: [0.5, 1.4, 1.0], P.PRESET_BUTTERBUR: [0.3, 1.3, 2.0], P.PRESET_RIVER_MOSS: [0.002, 0.06, 0.4], P.PRESET_LIVERWORT: [0.001, 0.03, 0.4]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		g.season = summer
		var ok := true
		var info := []
		for sd in 4:
			g.seed = sd
			var m := g.generate()
			var bb := _box(m)
			ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 30000
			info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.1f to %.0f cm tall, under %.0f cm across, under 30k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	# River moss trails downstream: along +X far more than across.
	var rm := PlantGenerator.new()
	rm.preset = P.PRESET_RIVER_MOSS
	var rb := _box(rm.generate())
	_check("river_moss: shoots trail along +X (downstream)", rb.end.x > 2.0 * absf(rb.position.x) and rb.size.x > rb.size.z * 0.9, [rb.position, rb.end])
	# Butterbur in April: flower spikes, the leaves barely up; in July big leaves, no spikes.
	var bg := PlantGenerator.new()
	bg.preset = P.PRESET_BUTTERBUR
	bg.apply_preset_colors()
	var spring_petals := 0
	var summer_petals := 0
	var spring_w := 0.0
	var summer_w := 0.0
	for sd in 4:
		bg.seed = sd
		bg.season = {"forcing": 180.0, "day_of_year": 105, "senescence": 0.0}
		var m := bg.generate()
		spring_petals += _surface_tris(m, "petal")
		spring_w = maxf(spring_w, _box(m).size.x)
		bg.season = summer
		m = bg.generate()
		summer_petals += _surface_tris(m, "petal")
		summer_w = maxf(summer_w, _box(m).size.x)
	_check("butterbur: spikes in April before the leaves, big leaves and no spikes in July", spring_petals > 500 and summer_petals == 0 and summer_w > 2.0 * spring_w, [spring_petals, summer_petals, spring_w, summer_w])
	for st in P.BANKS_MAX:
		var set := P.make_banks(st, 1, false)
		var ok := set.size() >= 2
		for sp in set:
			ok = ok and (sp as PlantSpecies).meshes.size() == 1 and (sp as PlantSpecies).has_meta("banks")
		_check("bank set %d: species with meshes, placed by the water" % st, ok, [set.size()])
	var river := P.make_stones(P.STONES_RIVER, 1, false)
	var aquatic := 0
	for sp in river:
		var s := sp as PlantSpecies
		if s.stone_top and s.stone_top_water.x < 0.0 and s.follow_flow and s.water_depth_range.y > 0.5:
			aquatic += 1
	_check("river stones: an aquatic moss on the tops under the water, trailing downstream", aquatic == 1, aquatic)

# Bog and moor plants (docs/ideas/vegetation.md): sizes from the floras, cotton grass in cotton
# in July, the sets kept to wet, gentle ground with hummocks and hollows.
func _bog_checks() -> void:
	var P := PlantGenerator
	var summer := {"forcing": 1000.0, "day_of_year": 190, "senescence": 0.0}
	var sizes := {P.PRESET_SPHAGNUM: [0.05, 0.4, 1.1], P.PRESET_COTTONGRASS: [0.15, 0.7, 0.9], P.PRESET_BOG_ASPHODEL: [0.05, 0.45, 0.45], P.PRESET_SUNDEW: [0.003, 0.25, 0.12]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		g.season = summer
		var ok := true
		var info := []
		for sd in 4:
			g.seed = sd
			var m := g.generate()
			var bb := _box(m)
			ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 30000
			info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.1f to %.0f cm tall, under %.0f cm across, under 30k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	var cg := PlantGenerator.new()
	cg.preset = P.PRESET_COTTONGRASS
	cg.apply_preset_colors()
	var cotton_july := 0
	var cotton_april := 0
	for sd in 4:
		cg.seed = sd
		cg.season = summer
		cotton_july += _surface_tris(cg.generate(), "petal")
		cg.season = {"forcing": 150.0, "day_of_year": 110, "senescence": 0.0}
		cotton_april += _surface_tris(cg.generate(), "petal")
	_check("cottongrass: white cotton heads in July, none while flowering in April", cotton_july > 500 and cotton_april < cotton_july / 4, [cotton_july, cotton_april])
	for st in P.BOG_MAX:
		var set := P.make_bog(st, 1, false)
		var ok := set.size() >= 5
		var hum := 0
		var hol := 0
		for sp in set:
			var s := sp as PlantSpecies
			ok = ok and s.meshes.size() == 1 and s.has_meta("bog") and s.wetness_range.x >= 8.0 and s.slope_range.y <= 8.0
			if s.patch_scale > 0.0:
				if s.patch_invert:
					hol += 1
				else:
					hum += 1
		_check("bog set %d: wet, gentle ground; species on hummocks and in hollows" % st, ok and hum >= 1 and hol >= 1, [set.size(), hum, hol])

# Dune plants (docs/ideas/vegetation.md, "Dune grass"): sizes, the dune sets by distance to the water.
func _dune_checks() -> void:
	var P := PlantGenerator
	var summer := {"forcing": 1200.0, "day_of_year": 210, "senescence": 0.0}
	var sizes := {P.PRESET_MARRAM: [0.4, 1.4, 1.5], P.PRESET_LYME_GRASS: [0.25, 1.3, 1.3], P.PRESET_SEA_HOLLY: [0.12, 0.7, 0.7]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		g.season = summer
		var ok := true
		var info := []
		for sd in 4:
			g.seed = sd
			var m := g.generate()
			var bb := _box(m)
			ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 30000
			info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.0f to %.0f cm tall, under %.0f cm across, under 30k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	var near := []
	for st in P.DUNES_MAX:
		var set := P.make_dunes(st, 1, false)
		var ok := set.size() >= 3
		if st == P.DUNES_SLACK:
			# The slack is placed by its water table alone (10 to 60 cm down in summer, shallow winter pools
			# dried by summer) on the flat hollow floor, not by distance to the sea.
			var tables := []
			for sp in set:
				var s := sp as PlantSpecies
				var table := s.get_rule_range(PlantSpecies.RULE_WATER_TABLE)
				ok = ok and s.meshes.size() == 1 and s.has_meta("dunes") and table != Vector2(0, 1) and table.x < table.y and table.y <= 1.0 and s.get_rule_range(PlantSpecies.RULE_WATER_DEPTH).y <= 0.2 and s.slope_range.y <= 15.0 and s.wind_frontal_area < 0.0
				tables.append(table)
			_check("dune set %d (slacks): by the water table, on the flat hollow floor, sheltering it" % st, ok, [set.size(), tables])
			continue
		var lo := 1e9
		for sp in set:
			var s := sp as PlantSpecies
			ok = ok and s.meshes.size() == 1 and s.has_meta("dunes") and s.water_distance_range.x > 0.0 and s.slope_range.y <= 36.0 and s.wind_frontal_area < 0.0
			lo = minf(lo, s.water_distance_range.x)
		near.append(lo)
		_check("dune set %d: on land by the water, gentle enough for sand, sheltering it" % st, ok, [set.size(), lo])
	_check("dune sets run inland: embryo, mobile, fixed", near[0] < near[1] + 0.01 and near[1] < near[2], near)

# Alpine and scree plants (docs/ideas/vegetation.md, "Alpine and scree plants"): sizes (all low,
# hugging the ground), the sets above the treeline, sorted by relief, snow and scree.
# Salt marsh and shingle (docs/ideas/vegetation.md, "Salt marsh and shingle plants"): sizes in
# summer and in late-summer flower, and the sets zoned up the tidal frame.
func _saltmarsh_checks() -> void:
	var P := PlantGenerator
	var sizes := {P.PRESET_GLASSWORT: [0.06, 0.32, 0.45], P.PRESET_CORD_GRASS: [0.25, 1.05, 1.3], P.PRESET_SEA_PURSLANE: [0.06, 0.45, 0.9], P.PRESET_SEA_ASTER: [0.04, 0.65, 0.5], P.PRESET_SEA_LAVENDER: [0.02, 0.45, 0.45], P.PRESET_SEA_KALE: [0.07, 0.65, 1.1], P.PRESET_SEA_CAMPION: [0.015, 0.2, 0.45], P.PRESET_HORNED_POPPY: [0.03, 0.95, 0.8]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		var ok := true
		var info := []
		for season in [{"forcing": 600.0, "day_of_year": 170, "senescence": 0.0}, {"forcing": 1700.0, "day_of_year": 225, "senescence": 0.0}]:
			g.season = season
			for sd in 3:
				g.seed = sd
				var m := g.generate()
				var bb := _box(m)
				ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 40000 and bb.position.y > -0.05
				info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.1f to %.0f cm tall, under %.0f cm across, under 40k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	var lows := []
	for st in P.SALTMARSH_MAX:
		var set := P.make_saltmarsh(st, 1, false)
		var ok := set.size() >= 2
		var lo := 100.0
		for sp in set:
			var s := sp as PlantSpecies
			var t: Vector2 = s.tide_height_range
			lo = minf(lo, t.x)
			ok = ok and s.meshes.size() == 1 and s.has_meta("saltmarsh") and t.x >= 0.0 and t.y <= 4.01
			if st == P.SALTMARSH_SHINGLE:
				ok = ok and s.beach_range.x > 0.0 and t.x >= 1.79
			else:
				ok = ok and s.slope_range.y <= 3.01 and s.coast_exposure_range.y <= 0.31 and t.y <= 2.0
		lows.append(lo)
		_check("saltmarsh set %d: on its own band of the tidal frame, marsh sheltered and level, shingle on the backshore" % st, ok, set.size())
	_check("saltmarsh sets run up the shore: pioneer, mid, high, shingle", lows[0] < lows[1] and lows[1] < lows[2] and lows[2] < lows[3], lows)
	var red := PlantGenerator.make_saltmarsh(P.SALTMARSH_PIONEER, 1, false, {"forcing": 2000.0, "day_of_year": 290, "senescence": 0.3})
	var green := PlantGenerator.make_saltmarsh(P.SALTMARSH_PIONEER, 1, false, {"forcing": 900.0, "day_of_year": 190, "senescence": 0.0})
	_check("glasswort and cord-grass carry pollen tags; cord-grass sheds pollen", (green[1] as PlantSpecies).get_meta("pollen", 0.0) > 0.0 and int((green[0] as PlantSpecies).get_meta("plant_preset", -1)) == P.PRESET_GLASSWORT, [green[1].get_meta("pollen", 0.0)])
	_check("both glasswort seasons build", (red[0] as PlantSpecies).meshes.size() == 1 and (green[0] as PlantSpecies).meshes.size() == 1, null)

# Field margins (docs/ideas/vegetation.md, "Farmland", stage 3): sizes in leaf, in flower and in
# seed, and the sets keep to the field's edge (headland weeds inside it, the verge outside).
func _margin_checks() -> void:
	var P := PlantGenerator
	var sizes := {P.PRESET_CORN_POPPY: [0.015, 0.85, 0.6], P.PRESET_CORNFLOWER: [0.015, 0.95, 0.5], P.PRESET_MAYWEED: [0.03, 0.6, 0.9], P.PRESET_COW_PARSLEY: [0.08, 1.6, 1.0]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		var ok := true
		var info := []
		for season in [{"forcing": 450.0, "day_of_year": 130, "senescence": 0.0}, {"forcing": 1000.0, "day_of_year": 185, "senescence": 0.0}, {"forcing": 2100.0, "day_of_year": 260, "senescence": 0.2}]:
			g.season = season
			for sd in 3:
				g.seed = sd
				var m := g.generate()
				var bb := _box(m)
				ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 40000 and bb.position.y > -0.05
				info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.1f to %.0f cm tall, under %.0f cm across, under 40k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	var summer := {"forcing": 1000.0, "day_of_year": 185, "senescence": 0.0}
	var head := P.make_margin(P.MARGIN_HEADLAND, 1, false, summer)
	var verge := P.make_margin(P.MARGIN_VERGE, 1, false, summer)
	var ok_h := head.size() >= 3
	for sp in head:
		var r: Vector2 = (sp as PlantSpecies).field_edge_range
		ok_h = ok_h and r.x < 0.0 and r.y <= 1.01 and sp.has_meta("field_margin")
	var ok_v := verge.size() >= 3
	for sp in verge:
		var r: Vector2 = (sp as PlantSpecies).field_edge_range
		ok_v = ok_v and r.x > 0.0 and r.y <= 5.0 and sp.has_meta("field_margin")
	_check("headland weeds grow in the crop's outer metres, up to the edge", ok_h, head.size())
	_check("verge plants keep outside the field, within 5 m", ok_v, verge.size())
	var spring := P.make_margin(P.MARGIN_VERGE, 1, false, {"forcing": 450.0, "day_of_year": 130, "senescence": 0.0})
	_check("cow parsley flowers in spring", (spring[0] as PlantSpecies).density > 0.0 and int((spring[0] as PlantSpecies).get_meta("plant_preset", -1)) == P.PRESET_COW_PARSLEY, spring[0].density)

# Atlantic heath (docs/ideas/vegetation.md, "Next round candidates (17 Nov)"): the dwarf shrubs'
# sizes in leaf and in flower, and the sets on their own water and coast bands.
func _heath_checks() -> void:
	var P := PlantGenerator
	var sizes := {P.PRESET_BELL_HEATHER: [0.08, 0.6, 0.7], P.PRESET_CROSS_LEAVED_HEATH: [0.06, 0.6, 0.7], P.PRESET_CROWBERRY: [0.01, 0.15, 0.75]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		var ok := true
		var info := []
		for season in [{"forcing": 500.0, "day_of_year": 160, "senescence": 0.0}, {"forcing": 1300.0, "day_of_year": 230, "senescence": 0.0}]:
			g.season = season
			for sd in 3:
				g.seed = sd
				var m := g.generate()
				var bb := _box(m)
				ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 50000 and bb.position.y > -0.05 # Real needles: dense dwarf shrubs.
				info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.1f to %.0f cm tall, under %.0f cm across, under 50k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	for st in P.HEATH_MAX:
		var set := P.make_heath(st, 1, false)
		var ok := set.size() >= 3
		for sp in set:
			var s := sp as PlantSpecies
			# TreeGenerator's woody shrubs carry their fire-regrowth variants (one mesh per burn-age band).
			ok = ok and (s.meshes.size() == 1 or s.has_meta("woody_shrub")) and s.has_meta("heath") and s.precipitation_range.x >= 600.0 and s.season_temperature_range.x > 6.0 and s.shade_range.y <= 0.31
			var w: Vector2 = s.wetness_range
			if st == P.HEATH_DRY:
				ok = ok and w.y <= 8.0
			elif st == P.HEATH_WET:
				ok = ok and w.x >= 6.5
			else:
				ok = ok and s.coast_exposure_range.x >= 0.39 and s.tide_height_range.x >= 5.0
		_check("heath set %d: oceanic, open, below the alpine belt, on its own water or coast band" % st, ok, set.size())
		# TreeGenerator's gorse and broom lead the dry set, gorse cushions the maritime one; none on wet heath.
		var woody := 0
		for i in set.size():
			if (set[i] as PlantSpecies).has_meta("woody_shrub"):
				woody += 1
				ok = ok and i < 3
		_check("heath set %d: woody shrubs first (gorse, broom)" % st, woody == [3, 0, 1][st] and ok, woody)

# Mediterranean scrub dwarf shrubs (docs/ideas/vegetation.md): sizes from Flora iberica in spring
# and in summer drought, the rockrose's summer-folded leaves, the garrigue and maquis sets.
func _scrub_checks() -> void:
	var P := PlantGenerator
	# Height range, the most width and the triangle budget (rosemary, the biggest, a dense bush to a metre).
	var sizes := {P.PRESET_ROSEMARY: [0.25, 1.1, 1.3, 85000], P.PRESET_FRENCH_LAVENDER: [0.15, 0.7, 0.9, 60000], P.PRESET_THYME: [0.05, 0.3, 0.5, 60000], P.PRESET_SAGE_ROCKROSE: [0.1, 0.6, 1.1, 60000]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		var ok := true
		var info := []
		for season in [{"forcing": 700.0, "day_of_year": 110, "senescence": 0.0}, {"forcing": 2200.0, "day_of_year": 215, "senescence": 0.0}]:
			g.season = season
			for sd in 3:
				g.seed = sd
				var m := g.generate()
				var bb := _box(m)
				ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < sizes[p][3] and bb.position.y > -0.05
				info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.0f to %.0f cm tall, under %.0f cm across, under %dk triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100, sizes[p][3] / 1000], ok, info)
	# Lavender in April carries its bracts (petal surface); in August only leaves and dead heads.
	var lv := PlantGenerator.new()
	lv.preset = P.PRESET_FRENCH_LAVENDER
	lv.season = {"forcing": 800.0, "day_of_year": 110, "senescence": 0.0}
	var spring := _surface_tris(lv.generate(), "petal")
	lv.season = {"forcing": 2400.0, "day_of_year": 220, "senescence": 0.0}
	var august := _surface_tris(lv.generate(), "petal")
	_check("french_lavender: purple bracts on the spikes in April, gone by August", spring > 200 and august == 0, [spring, august])
	for st in P.SCRUB_MAX:
		var set := P.make_scrub(st, 1, false)
		var ok := set.size() >= 3
		for sp in set:
			var s := sp as PlantSpecies
			ok = ok and (s.meshes.size() == 1 or s.has_meta("woody_shrub")) and s.has_meta("scrub") and s.january_temperature_range.x >= 2.0 and s.aridity_range.y <= 0.8 and s.precipitation_range.y <= 1200.0
			var sd: Vector2 = s.soil_depth_range
			ok = ok and (sd.y <= 0.5 if st == P.SCRUB_GARRIGUE else sd.x >= 0.3)
		_check("scrub set %d: mild, summer-dry, garrigue on thin soil and maquis on deep" % st, ok, set.size())
		# TreeGenerator's kermes oak and gum rockrose (and lentisk in the maquis) lead the set.
		var woody := 0
		for i in set.size():
			if (set[i] as PlantSpecies).has_meta("woody_shrub"):
				woody += 1
				ok = ok and i < 4
		_check("scrub set %d: woody shrubs first (kermes oak, gum rockrose, lentisk, fan palm)" % st, woody == [3, 4][st] and ok, woody)
	# TreeGenerator's woody shrubs take the same rules.
	var extra := PlantSpecies.new()
	P.apply_scrub_rules(extra, P.SCRUB_MAQUIS)
	_check("apply_scrub_rules: maquis rules on another species", extra.soil_depth_range.x >= 0.3 and extra.has_meta("scrub"), extra.soil_depth_range)

func _alpine_checks() -> void:
	var P := PlantGenerator
	var summer := {"forcing": 600.0, "day_of_year": 200, "senescence": 0.0}
	var sizes := {P.PRESET_MOSS_CAMPION: [0.015, 0.08, 0.26], P.PRESET_PURPLE_SAXIFRAGE: [0.008, 0.06, 0.3], P.PRESET_MOUNTAIN_AVENS: [0.02, 0.13, 0.32], P.PRESET_ALPINE_SEDGE: [0.03, 0.16, 0.3], P.PRESET_DWARF_WILLOW: [0.008, 0.05, 0.2], P.PRESET_ALPINE_TOADFLAX: [0.015, 0.1, 0.3]}
	for p in sizes:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		g.season = summer
		var ok := true
		var info := []
		for sd in 4:
			g.seed = sd
			var m := g.generate()
			var bb := _box(m)
			ok = ok and bb.end.y > sizes[p][0] and bb.end.y < sizes[p][1] and maxf(bb.size.x, bb.size.z) < sizes[p][2] and _tris(m) < 30000
			info.append([snappedf(bb.end.y, 0.001), snappedf(maxf(bb.size.x, bb.size.z), 0.001), _tris(m)])
		_check("%s: %.1f to %.0f cm tall, under %.0f cm across, under 30k triangles" % [NAMES[p], sizes[p][0] * 100, sizes[p][1] * 100, sizes[p][2] * 100], ok, info)
	for st in P.ALPINE_MAX:
		var set := P.make_alpine(st, 1, false)
		var ok := set.size() >= 3
		for sp in set:
			var s := sp as PlantSpecies
			ok = ok and s.meshes.size() == 1 and s.has_meta("alpine") and s.season_temperature_range.y <= 7.5 and s.temperature_range.y >= 100.0
			var c: Vector2 = s.curvature_range
			if st == P.ALPINE_FELLFIELD:
				ok = ok and c.y < 0.0
			elif st == P.ALPINE_SNOWBED:
				ok = ok and c.x > 0.0
			elif st == P.ALPINE_SCREE:
				ok = ok and s.talus_range.x >= 0.3
			else:
				ok = ok and s.talus_range.y <= 0.21 and s.soil_depth_range.x > 0.0
		_check("alpine set %d: above the treeline, on its own relief (ridges, slopes, hollows, scree)" % st, ok, set.size())
	# The treeline by the growing season (Paulsen and Koerner 2014), so an oceanic mountain (mild
	# winters, cool summers) carries alpine plants where its mean annual is still 2 to 3 C.
	var oceanic := PlantSpecies.season_temperature(-4.3, 9.3) # 1180 m on a Jan 1 C, Jul 17 C coast.
	var lowland := PlantSpecies.season_temperature(3.0, 15.0)
	var arctic := PlantSpecies.season_temperature(-25.0, 3.0) # Too short a season: counted as -10.
	_check("treeline by the growing season: an oceanic summit is alpine, lowland is not, a short season counts as cold", oceanic < 6.4 and lowland > 8.0 and arctic == -10.0, [oceanic, lowland, arctic])

func _surface_tris(m: Mesh, name: String) -> int:
	for si in m.get_surface_count():
		if m.surface_get_name(si) == name:
			return (m.surface_get_arrays(si)[Mesh.ARRAY_INDEX] as PackedInt32Array).size() / 3
	return 0

# Woodland-floor mushrooms (docs/ideas/mushrooms.md): real undersides, plausible sizes, the
# season, the floor sets.
func _mushroom_checks() -> void:
	var P := PlantGenerator
	var tall := {P.PRESET_FLY_AGARIC: [0.06, 0.32], P.PRESET_CEP: [0.04, 0.3], P.PRESET_CHANTERELLE: [0.02, 0.14], P.PRESET_BRITTLEGILL: [0.025, 0.16], P.PRESET_CLOUDED_AGARIC: [0.03, 0.22], P.PRESET_HONEY_FUNGUS: [0.04, 0.3]}
	for p in tall:
		var g := PlantGenerator.new()
		g.preset = p
		g.apply_preset_colors()
		var ok := true
		var info := []
		for sd in 4:
			g.seed = sd
			var m := g.generate()
			var under := 0
			var names := []
			for si in m.get_surface_count():
				names.append(m.surface_get_name(si))
				if m.surface_get_name(si) == "centre":
					under = (m.surface_get_arrays(si)[Mesh.ARRAY_INDEX] as PackedInt32Array).size() / 3
			var h := _box(m).end.y
			ok = ok and names.has("petal") and names.has("stem") and under > 200 and h > tall[p][0] and h < tall[p][1]
			info.append([snappedf(h, 0.001), under, _tris(m)])
		_check("%s: cap, stalk and a real underside (gills or tubes), %.0f to %.0f cm tall" % [NAMES[p], tall[p][0] * 100, tall[p][1] * 100], ok, info)
	var pres := [P.get_presence(P.PRESET_CEP, {}), P.get_presence(P.PRESET_CEP, {"day_of_year": 135, "soil_moisture": 0.7, "temperature": 12.0}), P.get_presence(P.PRESET_CEP, {"day_of_year": 270, "soil_moisture": 0.7, "temperature": 12.0}), P.get_presence(P.PRESET_CEP, {"day_of_year": 270, "soil_moisture": 0.1, "temperature": 12.0}), P.get_presence(P.PRESET_CEP, {"day_of_year": 300, "soil_moisture": 0.7, "temperature": -3.0}), P.get_presence(P.PRESET_CHANTERELLE, {"day_of_year": 190, "soil_moisture": 0.7, "temperature": 15.0})]
	_check("mushrooms: none in May, a flush in a moist autumn, none in drought or frost, chanterelles from early summer", pres[0] == 1.0 and pres[1] == 0.0 and pres[2] > 0.9 and pres[3] == 0.0 and pres[4] == 0.0 and pres[5] > 0.1 and pres[5] < 0.6, pres)
	var set := P.make_floor(P.FLOOR_MONTANE_CONIFER, 1, false)
	var found := {}
	var ring := 0.0
	var honey_beside := false
	for sp in set:
		var mm: Mesh = (sp as PlantSpecies).meshes[0]
		if (sp as PlantSpecies).has_meta("mushroom"):
			found[found.size()] = true
			if (sp as PlantSpecies).patch_ring > 0.0:
				ring = (sp as PlantSpecies).patch_ring
			if (sp as PlantSpecies).deadwood_rule == PlantSpecies.DEADWOOD_BESIDE:
				honey_beside = true
	_check("montane conifer floor: six mushrooms, the clouded agaric in rings, honey fungus beside deadwood", found.size() == 6 and ring > 0.0 and honey_beside, [found.size(), ring, honey_beside])

# Flowering by degree days (docs/ideas/vegetation-seasons.md, step 2).
func _bloom_checks() -> void:
	var P := PlantGenerator
	var s: Vector3 = P.get_bloom_shares(P.PRESET_KNAPWEED, {"forcing": 300.0, "day_of_year": 160})
	_check("knapweed before its window: leaves only", s.x > 0.99, s)
	s = P.get_bloom_shares(P.PRESET_KNAPWEED, {"forcing": 1300.0, "day_of_year": 220})
	_check("knapweed in August: mostly in flower, some in seed", s.y > 0.5 and s.z > 0.2, s)
	s = P.get_bloom_shares(P.PRESET_KNAPWEED, {"forcing": 1900.0, "day_of_year": 300})
	_check("knapweed in autumn: seed heads standing", s.z > 0.99, s)
	s = P.get_bloom_shares(P.PRESET_KNAPWEED, {"forcing": 0.0, "day_of_year": 30})
	_check("knapweed in January: some of last year's stalks", s.z > 0.2 and s.z < 0.6, s)
	s = P.get_bloom_shares(P.PRESET_WOOD_ANEMONE, {"forcing": 200.0, "day_of_year": 110})
	_check("anemone in April: in flower", s.y > 0.6, s)
	s = P.get_bloom_shares(P.PRESET_WOOD_ANEMONE, {"forcing": 1000.0, "day_of_year": 200})
	_check("anemone in July: done", s.x > 0.99, s)
	s = P.get_bloom_shares(P.PRESET_DAISY, {"forcing": 900.0, "day_of_year": 190})
	_check("daisy in summer: flowering on, a quarter in seed", s.y > 0.6 and s.z > 0.15 and s.z < 0.3, s)
	s = P.get_bloom_shares(P.PRESET_NETTLE, {"forcing": 100.0})
	_check("no window: always as built", s == Vector3(0, 1, 0), s)
	var presets := [P.PRESET_DANDELION, P.PRESET_CLOVER, P.PRESET_DAISY, P.PRESET_BUTTERCUP, P.PRESET_THISTLE, P.PRESET_YARROW, P.PRESET_FOXGLOVE, P.PRESET_WOOD_SORREL, P.PRESET_WOODRUFF, P.PRESET_WOOD_ANEMONE, P.PRESET_VIOLET, P.PRESET_HERB_ROBERT, P.PRESET_HEATHER, P.PRESET_KNAPWEED, P.PRESET_SCABIOUS, P.PRESET_WILD_CARROT, P.PRESET_SORREL, P.PRESET_STONECROP, P.PRESET_SAXIFRAGE, P.PRESET_THRIFT]
	var days := [[0.0, 20], [200.0, 110], [500.0, 150], [1000.0, 200], [1500.0, 240], [1900.0, 300]]
	for p in presets:
		var g := PlantGenerator.new()
		g.textures = false
		g.lods = false
		g.preset = p
		g.seed = 3
		var plain := _tris(g.generate())
		g.season = {}
		var ok := _tris(g.generate()) == plain
		var line := ""
		var heights := []
		for d in days:
			g.season = {"forcing": d[0], "day_of_year": d[1]}
			var tot := 0
			var hmax := 0.0
			for sd in 4:
				g.seed = 3 + sd
				var m := g.generate()
				tot += _tris(m)
				hmax = maxf(hmax, _box(m).end.y)
				ok = ok and _tris(m) > 20
			g.seed = 3
			heights.append(hmax)
			line += " %d:%d/%.2f" % [int(d[0]), tot, hmax]
		_check("%s through the year (forcing:tris/height)%s" % [NAMES[p], line], ok, plain)
	# Tall flowers: rosettes before the stems bolt, tall in flower.
	var k := PlantGenerator.new()
	k.textures = false
	k.preset = P.PRESET_KNAPWEED
	k.seed = 5
	k.season = {"forcing": 300.0, "day_of_year": 160}
	var low := _box(k.generate()).end.y
	k.season = {"forcing": 1000.0, "day_of_year": 200}
	var high := _box(k.generate()).end.y
	_check("knapweed: rosette in May, tall in July", low < 0.15 and high > 0.3, Vector2(low, high))
	# Ferns and spring plants through the year (step 3), on a default WeatherMap3D's days.
	var wm := WeatherMap3D.new()
	add_child(wm)
	var seasons := {}
	for d in [45, 125, 200, 345]:
		wm.season_day = d
		seasons[d] = wm.get_season()
	wm.queue_free()
	for p in [P.PRESET_BRACKEN, P.PRESET_FERN, P.PRESET_PARSLEY_FERN]:
		var g := PlantGenerator.new()
		g.textures = false
		g.preset = p
		g.seed = 2
		var hs := {}
		for d in seasons:
			g.season = seasons[d]
			hs[d] = _box(g.generate()).end.y
		var tall := 0.4 if p == P.PRESET_BRACKEN else (0.15 if p == P.PRESET_FERN else 0.08)
		_check("%s: flat in winter, croziers in May, full in July, no taller in December" % NAMES[p], hs[45] < 0.25 and hs[125] < hs[200] and hs[200] > tall and hs[345] <= hs[200], hs)
	var pres := [P.get_presence(P.PRESET_WOOD_ANEMONE, seasons[45]), P.get_presence(P.PRESET_WOOD_ANEMONE, {"forcing": 200.0}), P.get_presence(P.PRESET_WOOD_ANEMONE, seasons[200]), P.get_presence(P.PRESET_FERN, seasons[200])]
	_check("anemone above ground in spring only", pres[0] == 0.0 and pres[1] == 1.0 and pres[2] == 0.0 and pres[3] == 1.0, pres)

# Mean cosines on the surfaces with a normal map (1 without any): x between the tangents and the way U runs over the
# triangles, y between the binormals and the way up in the texture, against V.
# The lowest are needle litter (0.63) and sundew (0.74).
func _tangents_follow_uv(m: Mesh) -> Vector2:
	var sum := Vector2.ZERO
	var area := 0.0
	for si in m.get_surface_count():
		var mat := m.surface_get_material(si) as ShaderMaterial
		if mat == null or mat.get_shader_parameter("normal_tex") == null:
			continue
		var a := m.surface_get_arrays(si)
		var v: PackedVector3Array = a[Mesh.ARRAY_VERTEX]
		var nm: PackedVector3Array = a[Mesh.ARRAY_NORMAL]
		var t: PackedFloat32Array = a[Mesh.ARRAY_TANGENT]
		var uv: PackedVector2Array = a[Mesh.ARRAY_TEX_UV]
		var ix: PackedInt32Array = a[Mesh.ARRAY_INDEX]
		for i in range(0, ix.size(), 3):
			var e1 := v[ix[i + 1]] - v[ix[i]]
			var e2 := v[ix[i + 2]] - v[ix[i]]
			var d1 := uv[ix[i + 1]] - uv[ix[i]]
			var d2 := uv[ix[i + 2]] - uv[ix[i]]
			var det := d1.cross(d2)
			if absf(det) < 1e-9:
				continue
			var w := e1.cross(e2).length()
			var along := ((e1 * d2.y - e2 * d1.y) / det).normalized()
			var up := -((e2 * d1.x - e1 * d2.x) / det).normalized()
			var tan := Vector3(t[ix[i] * 4], t[ix[i] * 4 + 1], t[ix[i] * 4 + 2])
			sum += w * Vector2(along.dot(tan), up.dot(nm[ix[i]].cross(tan) * t[ix[i] * 4 + 3]))
			area += w
	return sum / area if area > 0.0 else Vector2.ONE

func _process(_d: float) -> void:
	n += 1
	# Raster waits for the wind and the trample field to settle; a traced frame costs minutes here.
	var settle := 90 if (push or wind != Vector2.ZERO) and raster else (40 if taa else 8)
	if n < settle:
		return
	if seq > 0 and n < settle + seq:
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(out.get_basename() + "_%03d.png" % (n - settle))
		return
	set_process(false)
	await RenderingServer.frame_post_draw
	if not out.is_empty():
		get_viewport().get_texture().get_image().save_png(out)
		print("saved ", out)
	get_tree().quit()


# --rigid: every plant material in the scene sways rigidly (set as each node enters, MultiMesh meshes included).
func _rigid_node(n: Node) -> void:
	if rigid < 0.0 or not (n is GeometryInstance3D):
		return
	var m: Mesh = null
	if n is MeshInstance3D:
		m = n.mesh
	elif n is MultiMeshInstance3D and n.multimesh != null:
		m = n.multimesh.mesh
	if m == null:
		return
	for si in m.get_surface_count():
		var mat := m.surface_get_material(si) as ShaderMaterial
		if mat != null:
			mat.set_shader_parameter("rigid_sway", true)
			mat.set_shader_parameter("rigid_weight", rigid)


# Shader TIME from the bench's own clock (RenderingServer.set_shader_time(), fork): TIME-driven animation (wind, water,
# sky) then matches from launch to launch however many frames loading took. Older engines without it keep engine time.
static func _bench_time(p_seconds: float) -> void:
	if RenderingServer.has_method(&"set_shader_time"):
		RenderingServer.call(&"set_shader_time", p_seconds)
