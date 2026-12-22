extends Node3D
# Terrain from survey data (docs/ideas/survey-terrain.md, items 1 and 2): a surface class map on TerrainMaterial3D and
# a PlantSurvey on VegetationField3D, over a 64 m square of flat ground with a road (asphalt), a gravel verge and
# paving, the rest left to the material's own rules.
#
# godot --path docs/bench/survey_terrain --rendering-driver vulkan -- [options]
#   --test         run the checks, print PASS/FAIL, quit
#   --out=a.png    save raster and path-traced shots (a_raster.png, a_pt.png) of the road edge
#   --res=WxH      window size (default 960x540)
#   --pt-spp=N     path-traced samples per pixel (default 64)
#   --no-classes   the same scene without the class map (the before frame)

const SIZE := 64.0
const PX := 64 # class map texels a side: 1 m each
const CODE_GRASS := 30 # ESA WorldCover codes; 30 grassland is left to the rules
const CODE_ROAD := 50 # built-up, here mapped to asphalt
const CODE_GRAVEL := 60 # bare, here mapped to gravel
const CODE_PAVING := 51 # a code of the user's own for paving

var kv := {}
var fails := 0
var mat: TerrainMaterial3D
var field: VegetationField3D
var survey: PlantSurvey
var cam: Camera3D
var env: Environment

func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		fails += 1

func class_of(x: float, z: float) -> int:
	if x < -4.0:
		return CODE_ROAD if x > -14.0 else CODE_PAVING
	if x < 0.0:
		return CODE_GRAVEL
	return CODE_GRASS

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	var res: PackedStringArray = String(kv.get("res", "960x540")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))

	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, -130, 0)
	sun.shadow_enabled = true
	add_child(sun)

	mat = TerrainMaterial3D.new()
	if not kv.has("no-classes"):
		var img := Image.create(PX, PX, false, Image.FORMAT_R8)
		for j in PX:
			for i in PX:
				var x := -SIZE * 0.5 + (i + 0.5) * SIZE / PX
				var z := -SIZE * 0.5 + (j + 0.5) * SIZE / PX
				img.set_pixel(i, j, Color8(class_of(x, z), 0, 0))
		mat.surface_class_rect = Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE)
		mat.set_surface_class(CODE_GRASS, TerrainMaterial3D.TARGET_NONE)
		mat.set_surface_class(CODE_ROAD, TerrainMaterial3D.TARGET_ASPHALT)
		mat.set_surface_class(CODE_GRAVEL, TerrainMaterial3D.TARGET_GRAVEL)
		mat.set_surface_class(CODE_PAVING, TerrainMaterial3D.TARGET_PAVING)
		mat.surface_class_map = img
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(SIZE, SIZE)
	pm.subdivide_width = 63
	pm.subdivide_depth = 63
	ground.mesh = pm
	ground.material_override = mat
	add_child(ground)

	cam = Camera3D.new()
	cam.fov = 60.0
	add_child(cam)
	cam.position = Vector3(-2.0, 1.7, 10.0)
	cam.look_at(Vector3(-6.0, 0.0, 0.0))
	cam.make_current()

	_plants()
	if kv.has("test"):
		await _test()
		print("SURVEY_TERRAIN %s (%d failed)" % ["PASS" if fails == 0 else "FAIL", fails])
		get_tree().quit(1 if fails else 0)
		return
	if kv.has("out"):
		await _shots(String(kv["out"]))
	get_tree().quit()

# One tree species with two forms, 8 m and 12 m tall, crowns 2 m and 2.5 m.
func _plants() -> void:
	var sp := PlantSpecies.new()
	var meshes := []
	for d in [[8.0, 2.0], [12.0, 2.5]]:
		var cm := CylinderMesh.new()
		cm.height = d[0]
		cm.top_radius = d[1]
		cm.bottom_radius = d[1]
		var am := ArrayMesh.new()
		var arrays := cm.get_mesh_arrays()
		var v: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		for k in v.size():
			v[k].y += d[0] * 0.5 # base on the ground, top at the height
		arrays[Mesh.ARRAY_VERTEX] = v
		am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		meshes.append(am)
	sp.meshes = meshes
	sp.spacing = 5.0
	sp.footprint = 1.0
	sp.density = 1.0
	sp.canopy_radius = 2.0
	survey = PlantSurvey.new()
	survey.add_plant(Vector3(-9.0, 0.0, -10.0), 10.0, 0.0, 0) # on the road: only a survey puts it there
	survey.add_plant(Vector3(-20.0, 0.0, 8.0), 6.5, 1.5, 0)
	survey.add_plant(Vector3(12.0, 0.0, 3.0), 12.0, 3.0, 0)
	survey.add_plant(Vector3(20.0, 0.0, -15.0), 1.2, 0.0, 0) # under min_height: left out
	survey.complete = false
	field = VegetationField3D.new()
	field.populate_on_ready = false
	field.far_volume = false
	field.tile_size = 8.0
	var b := Biome.new()
	b.species = [sp]
	field.biome = b
	field.plant_survey = survey
	add_child(field)

func _placed() -> Array:
	var out := []
	for p in field.get_placements(0):
		if absf(p.x) < SIZE * 0.5 and absf(p.z) < SIZE * 0.5:
			out.append(p)
	return out

func _test() -> void:
	await get_tree().process_frame
	# Item 1: the material's own reads (the CPU side of the contract).
	check(mat.has_surface_classes(), "class map set")
	check(mat.get_surface_class_at(Vector3(-9, 0, 0)) == CODE_ROAD, "class code read back on the road")
	var w: PackedFloat32Array = mat.get_surface_weights_at(Vector3(-9, 0, 0))
	check(w.size() == TerrainMaterial3D.TARGET_MAX + 1 and w[TerrainMaterial3D.TARGET_ASPHALT] > 0.99, "road is all asphalt: %s" % [w])
	w = mat.get_surface_weights_at(Vector3(10, 0, 0))
	check(w[TerrainMaterial3D.TARGET_MAX] > 0.99, "grass class left to the rules: %s" % [w])
	w = mat.get_surface_weights_at(Vector3(-4.0, 0, 0)) # the road and gravel edge
	check(w[TerrainMaterial3D.TARGET_ASPHALT] > 0.2 and w[TerrainMaterial3D.TARGET_GRAVEL] > 0.2, "edge blends road and gravel: %s" % [w])
	check(is_equal_approx(mat.get_surface_plant_share_at(Vector3(-9, 0, 0)), 0.0), "no plants on asphalt by default")
	check(is_equal_approx(mat.get_surface_plant_share_at(Vector3(10, 0, 0)), 1.0), "plants on the rules' ground")
	mat.set_surface_plant_share(TerrainMaterial3D.SURFACE_GRAVEL, 0.3)
	check(absf(mat.get_surface_plant_share_at(Vector3(-2, 0, 0)) - 0.3) < 0.01, "gravel share set to 0.3")
	# Through the world contract, as the plant fields read it.
	var g: WorldGround = WorldContracts.get_ground()
	check(absf(g.plant_share_at(Vector3(-9, 0, 0))) < 0.01, "WorldGround.plant_share_at on the road")
	check(g.surface_class_at(Vector3(-9, 0, 0)) == CODE_ROAD, "WorldGround.surface_class_at on the road")
	var c: Color = g.albedo_at(Vector3(-9, 0, 0))
	print("INFO asphalt albedo through WorldGround: %s" % [c])
	check(absf(c.r - 0.12) < 0.04, "asphalt albedo from the default (aged asphalt 0.12 linear)")
	# Item 2: known plants.
	field.populate()
	var placed := _placed()
	var known := [Vector3(-9, 0, -10), Vector3(-20, 0, 8), Vector3(12, 0, 3)]
	for k in known:
		var hit := false
		for p in placed:
			if Vector2(p.x - k.x, p.z - k.z).length() < 0.05:
				hit = true
		check(hit, "surveyed plant at %s placed" % [k])
	var short_hit := false
	for p in placed:
		if Vector2(p.x - 20.0, p.z + 15.0).length() < 0.05:
			short_hit = true
	check(not short_hit, "plant under min_height left out")
	var on_road := 0
	var near_known := 0
	for p in placed:
		var is_known := false
		for k in known:
			if Vector2(p.x - k.x, p.z - k.z).length() < 0.05:
				is_known = true
		if is_known:
			continue
		if p.x < -4.0:
			on_road += 1
		for k in known:
			if Vector2(p.x - k.x, p.z - k.z).length() < 2.0:
				near_known += 1
	check(on_road == 0, "no generated plants on asphalt or paving (%d)" % on_road)
	check(near_known == 0, "generated plants keep clear of surveyed ones (%d within 2 m)" % near_known)
	var generated := placed.size() - known.size()
	check(generated > 10, "generated plants on the grass: %d" % generated)
	# Scale from the measured height: the nearest form, scaled to it.
	var inst: Array = field.get_instances_near(0, Vector3(12, 0, 3), 0.5)
	if inst.size() > 0:
		print("INFO instance near the 12 m plant: %s" % [inst[0]])
	# A complete survey: no generated crowned plants inside its area.
	survey.complete = true
	survey.area = Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE)
	field.populate()
	placed = _placed()
	check(placed.size() == known.size(), "complete survey: only the surveyed plants (%d)" % placed.size())

func _shots(out: String) -> void:
	var spp := int(kv.get("pt-spp", "64"))
	field.populate()
	for mode in ["raster", "pt"]:
		env.pathtracing_enabled = mode == "pt"
		env.pathtracing_samples_per_pixel = spp if mode == "pt" else 1
		ProjectSettings.settings_changed.emit()
		var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
		var n := 0
		var start := Time.get_ticks_msec()
		while n < 2 or ((int(RenderingServer.get_rendering_not_ready_reasons()) & mask) != 0 and Time.get_ticks_msec() - start < 900000):
			await RenderingServer.frame_post_draw
			n += 1
		for f in (4 if mode == "pt" else 24):
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var path := out.get_basename() + "_" + mode + ".png"
		get_viewport().get_texture().get_image().save_png(path)
		print("SURVEY_TERRAIN saved ", path)
