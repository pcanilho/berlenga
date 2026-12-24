extends Node3D
# A real place from open survey data (docs/ideas/real-place-hero.md): the Quais d'Ouchy, Lausanne, built from
# swisstopo's free geodata by tools/survey/swisstopo_import.py. Source: Federal Office of Topography swisstopo.
#
# python3 tools/survey/swisstopo_import.py --bbox 2538100,1150800,2538612,1151056 --raw RAW --out DATA
# godot --path docs/bench/real_place --rendering-driver vulkan -- --data=DATA [options]
#   --test         checks against the survey, PASS/FAIL, quit
#   --out=a.png    raster and path-traced shots (a_raster.png, a_pt.png)
#   --res=WxH      window size (default 960x540)
#   --pt-spp=N     path-traced samples per pixel (default 64)
#   --modes=raster,pt   which shots to take (default both); --settle=N raster frames before the shot (default 24)
#   --cam=E,N,H    camera position in LV95 metres and metres above the lake, or +H above the ground (default: on the
#                  lakeside promenade at eye height)
#   --look=E,N,H   the point it looks at
#   --date=M-D --time=H   the sun's date and local summer time (default 7-1 and 9.5); --clouds=0..1 cumulus cover
#                  (default 0.3); --weather=0 a plain sky
#   --fov=DEG      vertical field of view (default 50)
#   --variants=N   shapes grown per tree species and form (default 3, 1 in --test; 1 for software-renderer previews)
#   --tree-range=M draw range of whole trees (default: each species' own)
#   --stream=M     radius trees are placed whole in (default 300; 0 places them all); far trees stand past it
#   --msaa=0       one sample a pixel (default 8, raster)
#   --buildings=0  leave out the buildings (swisstopo_buildings.py)
#   --backdrop=0   leave out the far ground (swisstopo_backdrop.py); --far-trees=0 its trees
#   --trees=0      leave the surveyed trees out; --lines=0 the breaklines; --paint=0 the road paint (for timing)

const SETTLE := "24" # raster frames before a shot

var kv := {}
var fails := 0
var place: Dictionary
var centre := Vector2()
var land: Landscape3D
var mat: TerrainMaterial3D
var field: VegetationField3D
var far_land: Landscape3D
var far_field: VegetationField3D
var maps := {}  # each field's data map
var cam: Camera3D
var env: Environment
var heights: Image

func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		fails += 1

# LV95 (east, north) to the scene's x, z: the box's centre at the origin, north towards -z.
func to_xz(e: float, n: float) -> Vector2:
	return Vector2(e - centre.x, -(n - centre.y))

func to_v3(s: String) -> Vector3:
	var p := s.split(",")
	var xz := to_xz(float(p[0]), float(p[1]))
	var y := float(p[2])
	if p[2].begins_with("+"):
		y += ground_at(xz)
	return Vector3(xz.x, y, xz.y)

# The survey's height at a scene point (nearest sample).
func ground_at(xz: Vector2) -> float:
	var bb: Array = place["bbox"]
	var sp := float(place["spacing"])
	var i := clampi(int(round((xz.x + 0.5 * (float(bb[2]) - float(bb[0]))) / sp)), 0, heights.get_width() - 1)
	var j := clampi(int(round((xz.y + 0.5 * (float(bb[3]) - float(bb[1]))) / sp)), 0, heights.get_height() - 1)
	return heights.get_pixel(i, j).r

# The place's own light: the sun of its latitude, longitude, date and hour (SkyClock), under fair-weather cumulus
# (WeatherMap3D) in the scattering sky. The map puts the cloud base at the air's own condensation level, 125 m for each
# degree between its temperature and its dew point (Espy; Lawrence 2005, Bull. Am. Meteorol. Soc. 86:225).
func _light() -> void:
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	add_child(sun)
	var clock := SkyClock.new()
	add_child(clock)
	# LV95 to WGS84 by swisstopo's approximate formulas (good to a few metres).
	var y := (centre.x - 2600000.0) / 1000000.0
	var x := (centre.y - 1200000.0) / 1000000.0
	clock.longitude = (2.6779094 + 4.728982 * y + 0.791484 * y * x + 0.1306 * y * x * x - 0.0436 * y * y * y) / 0.36
	clock.latitude = (16.9023892 + 3.238272 * x - 0.270978 * y * y - 0.002528 * x * x - 0.0447 * y * y * x - 0.0140 * x * x * x) / 0.36
	clock.utc_offset = 2.0
	clock.metered = true # exposed for the light on the ground, as a camera's incident meter does
	var date: PackedStringArray = String(kv.get("date", "7-1")).split("-")
	clock.month = int(date[0])
	clock.day = int(date[1])
	clock.time_of_day = float(kv.get("time", "9.5"))
	clock.sun_light = clock.get_path_to(sun)
	var e: Dictionary = clock.get_ephemeris()
	print("REAL_PLACE sun at %.3f N %.3f E: %.1f degrees up, azimuth %.1f" % [clock.latitude, clock.longitude, e["sun_alt"], e["sun_az"]])
	var sky := Sky.new()
	env.sky = sky
	if kv.get("weather", "1") == "0" or kv.has("test"):
		sky.sky_material = ProceduralSkyMaterial.new()
		return
	var weather := WeatherMap3D.new()
	weather.extent = 8192.0
	weather.temperature = 17.0
	weather.humidity = 0.6
	weather.cloud_cover = float(kv.get("clouds", "0.3")) # 2 to 3 oktas
	add_child(weather)
	weather.sky_clock = weather.get_path_to(clock)
	weather.sun_light = weather.get_path_to(sun)
	print("REAL_PLACE cloud base %.0f m above the lake" % weather.get_cloud_base_now())
	var mat_sky := WeatherSkyMaterial.new()
	# Every cloud pixel drawn each frame. Drawn in turns, with the rest reprojected, near cumulus drifting on the wind
	# smeared into the clear sky beside them and kept a dotted fringe however long the shot settled (fixed in #807).
	mat_sky.cloud_reprojection = false
	sky.sky_material = mat_sky
	sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var p: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		kv[p[0]] = p[1] if p.size() > 1 else "1"
	var res: PackedStringArray = String(kv.get("res", "960x540")).split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	var dir := String(kv.get("data", ""))
	place = JSON.parse_string(FileAccess.get_file_as_string(dir.path_join("place.json")))
	if place == null or place.is_empty():
		push_error("REAL_PLACE: no place.json in --data=%s (run tools/survey/swisstopo_import.py)" % dir)
		get_tree().quit(2)
		return
	var bb: Array = place["bbox"]
	centre = Vector2((bb[0] + bb[2]) * 0.5, (bb[1] + bb[3]) * 0.5)
	var w := float(bb[2]) - float(bb[0])
	var h := float(bb[3]) - float(bb[1])
	var sp := float(place["spacing"])

	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	_light()

	# Heights (metres above the lake), the class map, markings and breaklines.
	var smp: Array = place["samples"]
	var buf := FileAccess.get_file_as_bytes(dir.path_join("heights.r32"))
	heights = Image.create_from_data(int(smp[0]), int(smp[1]), false, Image.FORMAT_RF, buf)
	land = Landscape3D.new()
	land.height_image = heights
	land.origin = Vector2(-w * 0.5, -h * 0.5)
	land.spacing = sp
	land.chunk_quads = 64
	land.auto_rebuild = false
	land.collision_enabled = true
	land.collision_radius = maxf(w, h)
	land.breakline_levels = int(kv.get("bl-levels", "3"))

	mat = TerrainMaterial3D.new()
	var cls := Image.load_from_file(dir.path_join("classes.png"))
	cls.convert(Image.FORMAT_R8)
	var codes: Dictionary = place["classes"]
	mat.surface_class_rect = Rect2(-w * 0.5, -h * 0.5, w, h)
	mat.set_surface_class(int(codes["water"]), TerrainMaterial3D.TARGET_SAND) # the lake bed by the shore
	mat.set_surface_class(int(codes["grass"]), TerrainMaterial3D.TARGET_NONE)
	mat.set_surface_class(int(codes["asphalt"]), TerrainMaterial3D.TARGET_ASPHALT)
	mat.set_surface_class(int(codes["paving"]), TerrainMaterial3D.TARGET_PAVING)
	if codes.has("gravel"):
		mat.set_surface_class(int(codes["gravel"]), TerrainMaterial3D.TARGET_GRAVEL)
	mat.set_surface_class(int(codes["rock"]), TerrainMaterial3D.TARGET_ROCK)
	mat.set_surface_class(int(codes["building"]), TerrainMaterial3D.TARGET_CONCRETE)
	mat.surface_class_map = cls
	var marks := []
	for m in place["markings"]:
		var tm := TerrainMarking.new()
		var pts := PackedVector2Array()
		for q in m["points"]:
			pts.append(to_xz(float(q[0]), float(q[1])))
		tm.points = pts
		tm.width = float(m["width"])
		if int(m["paint"]) == 1:
			# Yellow (Swiss bus stops and no-stopping zigzags). EN 1436 yellow class Y1 has a luminance factor of at
			# least 0.20; this sRGB sits inside its chromaticity box at about 0.4.
			tm.color = Color(0.86, 0.69, 0.12)
		marks.append(tm)
	if kv.get("paint", "1") != "0":
		mat.markings = marks
	land.material = mat

	var lines := []
	for L in place["breaklines"]:
		# A breakline's top side is on the left of its direction (as seen from above, north up): walk each line so
		# that the importer's uphill normal is on that side.
		var pts: Array = L.duplicate()
		if pts.size() >= 2:
			var a: Vector2 = to_xz(float(pts[0]["x"]), float(pts[0]["y"]))
			var b: Vector2 = to_xz(float(pts[1]["x"]), float(pts[1]["y"]))
			var up: Array = pts[0]["up"]
			if (b - a).cross(Vector2(float(up[0]), -float(up[1]))) < 0.0:
				pts.reverse()
		var bl := TerrainBreakline.new()
		for q in pts:
			bl.add_point(to_xz(float(q["x"]), float(q["y"])), float(q["top"]), float(q["bottom"]))
		lines.append(bl)
	if kv.get("lines", "1") != "0":
		land.breaklines = lines
	add_child(land)

	# Needles and leaves are thinner than a pixel: with one sample most are missed and conifers read as bare sticks. A
	# game's TAA or DLSS gathers them; 8x multisampling stands in for it in a still, as in the trees bench.
	get_viewport().msaa_3d = Viewport.MSAA_8X if kv.get("msaa", "1") != "0" else Viewport.MSAA_DISABLED
	cam = Camera3D.new()
	cam.fov = float(kv.get("fov", "50"))
	cam.far = 12000.0
	add_child(cam)
	cam.position = to_v3(String(kv.get("cam", "2538328,1150906,+1.7")))
	cam.look_at(to_v3(String(kv.get("look", "2538472,1150856,+2.5"))))
	cam.make_current()
	land.camera = land.get_path_to(cam)
	land.rebuild()

	_water(w, h)
	if kv.get("trees", "1") != "0":
		field = _trees(place["trees"], Rect2(-w * 0.5, -h * 0.5, w, h), land, float(kv.get("tree-range", "0")), 32.0)
	_backdrop(dir)
	_buildings(dir)
	if kv.get("grass", "1") != "0":
		_grass()
	for f in 6:
		await get_tree().process_frame
	if kv.has("test"):
		await _test()
		print("REAL_PLACE %s (%d failed)" % ["PASS" if fails == 0 else "FAIL", fails])
		get_tree().quit(1 if fails else 0)
		return
	if kv.has("out"):
		await _shots(String(kv["out"]))
	get_tree().quit()

# The lake's surface at the survey's lake level (0), past the box too, so the view across the water has no edge.
func _water(w: float, h: float) -> void:
	var water := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(20000, 20000)
	water.mesh = pm
	var wm := StandardMaterial3D.new()
	# Clear lake water over a pale bed: a dielectric (IOR 1.33) reflection over transmitted colour.
	wm.albedo_color = Color(0.05, 0.12, 0.13)
	wm.roughness = 0.04
	wm.metallic_specular = 0.5
	water.material_override = wm
	water.position = Vector3(0, float(place.get("water_level", 0.0)), 0)
	add_child(water)

# The surveyed trees, each as the species the importer gave it (place.json "species": a TreeGenerator preset name;
# empty when its leaf type is unsure, and then left out rather than drawn as the wrong tree).
const PRESETS := {
	"lime": TreeGenerator.PRESET_LIME, "beech": TreeGenerator.PRESET_BEECH,
	"sycamore maple": TreeGenerator.PRESET_SYCAMORE_MAPLE, "ash": TreeGenerator.PRESET_ASH,
	"oak": TreeGenerator.PRESET_OAK, "norway spruce": TreeGenerator.PRESET_NORWAY_SPRUCE,
	"silver fir": TreeGenerator.PRESET_SILVER_FIR, "scots pine": TreeGenerator.PRESET_SCOTS_PINE,
	"larch": TreeGenerator.PRESET_LARCH, "white willow": TreeGenerator.PRESET_WHITE_WILLOW,
	"black alder": TreeGenerator.PRESET_BLACK_ALDER, "birch": TreeGenerator.PRESET_BIRCH,
}

func _trees(trees: Array, area: Rect2, ground: Landscape3D, tree_range: float, tile: float) -> VegetationField3D:
	# One field species per (preset, form).
	var keys := []
	var tree_keys := PackedStringArray()
	for t in trees:
		var key := _tree_key(t)
		tree_keys.append(key)
		if key != "" and not keys.has(key):
			keys.append(key)
	var species := []
	for key in keys:
		var sp: PlantSpecies = _grown_form(key)
		if tree_range > 0.0:
			sp.visibility_range = tree_range
		species.append(sp)
	var survey := PlantSurvey.new()
	for i in trees.size():
		var t: Dictionary = trees[i]
		var k := keys.find(tree_keys[i])
		if k < 0:
			continue
		var xz := to_xz(float(t["x"]), float(t["y"]))
		survey.add_plant(Vector3(xz.x, 0.0, xz.y), float(t["height"]), float(t["crown"]), k)
	var names := keys
	print("REAL_PLACE trees: %d placed as %s" % [survey.get_count(), names])
	survey.complete = true
	# The plant map is square: the survey is complete over all of it, or the site rules would grow trees past the box.
	var side := maxf(area.size.x, area.size.y)
	survey.area = Rect2(area.get_center() - Vector2(side, side) * 0.5, Vector2(side, side))
	var vf := VegetationField3D.new()
	vf.populate_on_ready = false
	vf.far_volume = false
	vf.tile_size = tile
	# Whole trees round the camera; past them the far trees stand at the surveyed places, out to the skyline.
	vf.stream_radius = float(kv.get("stream", "300"))
	vf.far_trees_range = 9000.0
	var b := Biome.new()
	b.species = species
	vf.biome = b
	vf.plant_survey = survey
	add_child(vf)
	vf.stream_target = vf.get_path_to(cam)
	var dm := TerrainDataMap3D.new()
	dm.size = maxf(area.size.x, area.size.y)
	dm.resolution = 512
	dm.position = Vector3(area.get_center().x, 0.0, area.get_center().y)
	add_child(dm)
	if kv.get("dm-heights", "1") != "0":
		dm.height_source = dm.get_path_to(ground)
	vf.data_map = vf.get_path_to(dm)
	maps[vf] = dm
	return vf

# The far ground and its trees out to the skyline (tools/survey/swisstopo_backdrop.py), when the data has them. The
# importer sinks it under the place's own box, where the finer ground is drawn.
func _backdrop(dir: String) -> void:
	var f := FileAccess.get_file_as_string(dir.path_join("backdrop.json"))
	if f == "" or kv.get("backdrop", "1") == "0":
		return
	var bd: Dictionary = JSON.parse_string(f)
	var bb: Array = bd["bbox"]
	var nw := to_xz(float(bb[0]), float(bb[3]))
	var area := Rect2(nw, to_xz(float(bb[2]), float(bb[1])) - nw)
	var smp: Array = bd["samples"]
	far_land = Landscape3D.new()
	far_land.height_image = Image.create_from_data(int(smp[0]), int(smp[1]), false, Image.FORMAT_RF, FileAccess.get_file_as_bytes(dir.path_join("backdrop.r32")))
	far_land.origin = area.position
	far_land.spacing = float(bd["spacing"])
	far_land.chunk_quads = 64
	far_land.auto_rebuild = false
	far_land.collision_enabled = false
	var m := TerrainMaterial3D.new()
	var cls := Image.load_from_file(dir.path_join("backdrop_cls.png"))
	cls.convert(Image.FORMAT_R8)
	m.surface_class_rect = area
	m.set_surface_class(int(place["classes"]["water"]), TerrainMaterial3D.TARGET_SAND)
	m.set_surface_class(int(place["classes"]["grass"]), TerrainMaterial3D.TARGET_NONE)
	m.surface_class_map = cls
	far_land.material = m
	add_child(far_land)
	far_land.camera = far_land.get_path_to(cam)
	far_land.rebuild()
	if kv.get("trees", "1") != "0" and kv.get("far-trees", "1") != "0":
		far_field = _trees(bd["trees"], area, far_land, float(kv.get("tree-range", "0")), 128.0)
		maps[far_field].publish_shader_globals = false  # the place's own map serves the scene's shaders

# The buildings (tools/survey/swisstopo_buildings.py), when the data has them: surveyed shapes with roof colours from the
# photo and one plain wall, for the distance.
func _buildings(dir: String) -> void:
	var f := FileAccess.get_file_as_bytes(dir.path_join("buildings.f32")).to_float32_array()
	if f.is_empty() or kv.get("buildings", "1") == "0":
		return
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	st.set_smooth_group(-1)
	for i in range(0, f.size(), 7):
		st.set_color(Color(f[i + 3], f[i + 4], f[i + 5]))
		st.add_vertex(Vector3(f[i], f[i + 1], f[i + 2]))
	st.generate_normals()
	var m := StandardMaterial3D.new()
	m.vertex_color_use_as_albedo = true
	m.roughness = 0.9
	m.cull_mode = BaseMaterial3D.CULL_DISABLED  # the survey's faces have no agreed winding
	var mi := MeshInstance3D.new()
	mi.mesh = st.commit()
	mi.material_override = m
	add_child(mi)

# Grass on the grass class only (the class map's sealed and paved ground carries none: TerrainMaterial3D plant
# shares). A town lawn ("sward": "lawn") is mown to 4-6 cm and grows to about 10 cm between cuts (Grün Stadt Zürich,
# Rasenpflege); a meadow keeps the field's own default sward. Hay meadows the photo shows cut carry their stubble
# and windrows (GrassField3D.hay_meadows).
func _grass() -> void:
	var g := GrassField3D.new()
	g.radius = 60.0
	if String(place.get("sward", "lawn")) == "lawn":
		g.blade_height = Vector2(0.04, 0.10)
	var hm := []
	for m in place.get("hay_meadows", []):
		var poly := PackedVector2Array()
		for q in m["polygon"]:
			poly.append(to_xz(float(q[0]), float(q[1])))
		var ax: Array = m["axis"]
		hm.append({"polygon": poly, "row_angle": atan2(-float(ax[1]), float(ax[0])), "days": float(m["days"])})
	g.hay_meadows = hm
	add_child(g)
	if field:
		g.canopy_field = g.get_path_to(field)
		g.data_map = g.get_path_to(maps[field])

# A tree in a mapped stand grows whichever form is nearer its surveyed crown in width for its height, the rest
# open-grown. The lidar finds the trees that reach the top of the canopy, and those have the wide crowns: drawn as
# stand-grown poles they would leave most of the surveyed canopy bare.
func _tree_key(t: Dictionary) -> String:
	var sn := String(t.get("species", "lime"))
	if sn == "" or not PRESETS.has(sn):
		return ""
	var form := "open"
	if bool(t.get("stand", false)) and kv.get("forms", "") != "open":
		var split := sqrt(_form_width(sn + "|open") * _form_width(sn + "|stand"))
		if 2.0 * float(t["crown"]) < split * float(t["height"]):
			form = "stand"
	return sn + "|" + form

var grown := {}  # "preset|form" to its PlantSpecies
var form_widths := {}  # and to its mean crown width over height

func _grown_form(key: String) -> PlantSpecies:
	if not grown.has(key):
		var parts := key.split("|")
		var g := TreeGenerator.new()
		g.seed = 7 + PRESETS.keys().find(parts[0]) * 2 + int(parts[1] == "stand")
		g.set_preset(PRESETS[parts[0]])
		grown[key] = g.make_species(parts[1] == "stand", int(kv.get("variants", "1" if kv.has("test") else "3")))
	return grown[key]

func _form_width(key: String) -> float:
	if not form_widths.has(key):
		var sum := 0.0
		var meshes: Array = _grown_form(key).meshes
		for m in meshes:
			var a: AABB = m.get_aabb()
			sum += (a.size.x + a.size.z) * 0.5 / a.end.y
		form_widths[key] = sum / meshes.size()
	return form_widths[key]

func _breakline_distance(p: Vector2) -> float:
	var best := INF
	for L in place["breaklines"]:
		for k in L.size() - 1:
			var a := to_xz(float(L[k]["x"]), float(L[k]["y"]))
			var b := to_xz(float(L[k + 1]["x"]), float(L[k + 1]["y"]))
			best = minf(best, p.distance_to(Geometry2D.get_closest_point_to_segment(p, a, b)))
	return best

func _test() -> void:
	for f in 4:
		await get_tree().physics_frame
	# Heights: the scene's ground at the survey's samples (the importer's grid, read back through Landscape3D).
	var bb: Array = place["bbox"]
	var sp := float(place["spacing"])
	var worst := 0.0
	var beside := 0
	for k in 200:
		var i := (k * 37) % (heights.get_width() - 1)
		var j := (k * 53) % (heights.get_height() - 1)
		var want := heights.get_pixel(i, j).r
		var x := -0.5 * (float(bb[2]) - float(bb[0])) + i * sp
		var z := -0.5 * (float(bb[3]) - float(bb[1])) + j * sp
		# Within a grid step of a breakline the ground takes the line's own heights: a step, where the grid has a slope.
		if _breakline_distance(Vector2(x, z)) < sp:
			beside += 1
			continue
		worst = maxf(worst, absf(land.get_height(Vector3(x, 0, z)) - want))
	check(worst < 0.05, "ground at %d survey samples within 5 cm (worst %.3f m; %d beside a breakline left out)" % [200 - beside, worst, beside])
	check(beside < 20, "few samples left out: %d" % beside)
	check(place["trees"].size() > 50, "surveyed trees: %d" % place["trees"].size())
	check(place["markings"].size() > 20, "road paint traced: %d" % place["markings"].size())
	check(place["breaklines"].size() > 0, "breaklines: %d" % place["breaklines"].size())

func _shots(out: String) -> void:
	var spp := int(kv.get("pt-spp", "64"))
	await get_tree().physics_frame
	await get_tree().physics_frame
	for vf in maps:
		maps[vf].bake()
		if kv.get("stream", "300") == "0":
			vf.populate()
			continue
		vf.streaming = true
		vf.stream_budget_msec = 500.0
	# Nothing drawn while the trees are placed: a software renderer spends most of its time on frames nobody sees.
	get_viewport().disable_3d = true
	var t0 := Time.get_ticks_msec()
	var idle := 0
	while idle < 20 and Time.get_ticks_msec() - t0 < 900000:
		await get_tree().process_frame
		idle = idle + 1 if maps.keys().all(func(vf): return not vf.streaming or vf.is_stream_idle()) else 0
	get_viewport().disable_3d = false
	for vf in maps:
		vf.stream_budget_msec = 2.0
		print("REAL_PLACE far trees %d, placed in %d s" % [vf.get_far_tree_count(), (Time.get_ticks_msec() - t0) / 1000])
	for mode in String(kv.get("modes", "raster,pt")).split(","):
		env.pathtracing_enabled = mode == "pt"
		env.pathtracing_samples_per_pixel = spp if mode == "pt" else 1
		ProjectSettings.settings_changed.emit()
		var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
		var n := 0
		var start := Time.get_ticks_msec()
		while n < 2 or ((int(RenderingServer.get_rendering_not_ready_reasons()) & mask) != 0 and Time.get_ticks_msec() - start < 900000):
			await RenderingServer.frame_post_draw
			n += 1
		for f in (4 if mode == "pt" else int(kv.get("settle", SETTLE))):
			await get_tree().process_frame
		await RenderingServer.frame_post_draw
		var path: String = out.get_basename() + "_" + mode + ".png"
		get_viewport().get_texture().get_image().save_png(path)
		print("REAL_PLACE saved ", path)
