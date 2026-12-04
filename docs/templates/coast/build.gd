extends SceneTree
# Builds main.tscn for the coast template: one node per system, named by its role, with only the settings
# the guide changes. Run once after changing it: godot --headless --path docs/templates/coast -s build.gd

func _init() -> void:
	var root := Node3D.new()
	root.name = "Coast"
	root.set_script(load("res://main.gd"))

	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.shadow_enabled = true
	_own(root, sun)

	# One climate for the rivers, the weather and the plants: a mild, windy Atlantic coast.
	var climate := ClimateRecipe.new()
	climate.temperature_january = 6.0
	climate.temperature_july = 17.0
	climate.precipitation = 900.0

	var clock := SkyClock.new()
	clock.name = "SkyClock"
	clock.latitude = 45.0
	clock.longitude = 0.0
	clock.month = 6
	# High water at 16:00, so the sea runs open to the horizon; on day 21 the low tide bares the flats offshore.
	clock.day = 15
	clock.time_of_day = 16.0
	_own(root, clock)
	clock.sun_light = NodePath("../Sun")

	var weather := WeatherMap3D.new()
	weather.name = "Weather"
	weather.extent = 4096.0
	weather.climate = climate
	# A clear afternoon held as set (the clouds thread's preset), not run on from the climate.
	weather.transition_time = 0.0
	weather.cloud_regime_from_weather = false
	weather.cloud_cover = 0.15
	weather.cloud_type = 0.3
	weather.humidity = 0.45
	weather.temperature = 24.0
	weather.rain_rate = 0.0
	# The onshore breeze that drives the waves and leans the marram.
	weather.wind_speed = 6.0
	weather.wind_direction = Vector2(0, -1) # blowing inland, from the sea on +z
	_own(root, weather)
	weather.sky_clock = NodePath("../SkyClock")
	weather.sun_light = NodePath("../Sun")

	var env := Environment.new()
	var sky := Sky.new()
	var sky_mat := WeatherSkyMaterial.new()
	# No aircraft contrails: a straight streak across the sky reads as a fault in a still.
	sky_mat.set_shader_parameter("cloud_contrail_traffic", 0.0)
	sky.sky_material = sky_mat
	sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.pathtracing_sky_shader_enabled = true
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var we := WorldEnvironment.new()
	we.name = "Environment"
	we.environment = env
	_own(root, we)

	# The coast (the terrain thread's setup): the sea along the +z edge as the only outlet, and a coast line drawn
	# with the sea on its left; the generator shapes the beach, dunes and seabed. The headland is the high ground the
	# line skirts at its east end: a jut drawn out into the sea came out as a sea-level bar closing the bay.
	var terrain := TerrainGenerator3D.new()
	terrain.name = "Terrain"
	terrain.size = Vector2(2048, 2048)
	terrain.seed = 5
	terrain.base_uplift = 0.3
	terrain.outlet_edges = 0
	terrain.ocean_edges = TerrainGenerator3D.OUTLET_POSITIVE_Z
	terrain.glacial_enabled = false
	terrain.dunes_enabled = true
	terrain.climate_recipe = climate
	_own(root, terrain)
	var coast := TerrainGuide3D.new()
	coast.name = "Headland"
	coast.mode = TerrainGuide3D.MODE_COAST
	# A sandy beach along the bay for the dunes to build behind; the headland keeps its cliffs.
	coast.beach_width = 80.0
	var cc := Curve3D.new()
	for p in [Vector3(1000, 0, 250), Vector3(450, 0, 250), Vector3(40, 0, 320), Vector3(-1000, 0, 380)]:
		cc.add_point(p)
	coast.curve = cc
	_own(terrain, coast)
	# The bay's beach with a low coastal plain behind it (0-3 m over the sea for about 300 m, then a bluff), so the
	# generator builds dunes from the beach. Drawn for the bay only: on the coast line it would flatten the headland.
	var bay := TerrainGuide3D.new()
	bay.name = "BayBeach"
	bay.mode = TerrainGuide3D.MODE_BEACH
	bay.width = 500.0
	bay.beach_width = 80.0
	bay.plain_width = 300.0
	bay.plain_height = 2.0
	var bc := Curve3D.new()
	for p in [Vector3(-1000, 0, 380), Vector3(40, 0, 320)]:
		bc.add_point(p)
	bay.curve = bc
	_own(terrain, bay)

	var ground := Landscape3D.new()
	ground.name = "Ground"
	ground.material = TerrainMaterial3D.new()
	_own(root, ground)
	ground.source = NodePath("../Terrain")

	# The beach close up: sand grain, wind ripples and footprints as real relief round the camera.
	var sand := GroundSurface3D.new()
	sand.name = "Sand"
	sand.ground_type = GroundSurface3D.GROUND_SAND
	sand.wind_ripples = true
	_own(root, sand)
	sand.height_source = NodePath("../Terrain")
	sand.follow_target = NodePath("../Hero")

	# What the plants read: distance to the water, exposure to the sea, soil and climate, baked from the generated
	# ground (its geology carries the sea).
	var data := TerrainDataMap3D.new()
	data.name = "DataMap"
	data.size = 3072.0
	data.climate_recipe = climate
	_own(root, data)
	data.height_source = NodePath("../Terrain")
	data.geology_source = NodePath("../Terrain")

	# The backshore sward behind the beach: blades near the camera, a baked far shell and a ground tint.
	# It thins itself over the beach and dune sand.
	var grass_rules := PlantSpecies.new()
	grass_rules.slope_range = Vector2(0, 35)
	var grass := GrassField3D.new()
	grass.name = "Grass"
	grass.rules = grass_rules
	grass.ground_tint_enabled = true
	grass.far_shell = true
	grass.far_shell_range = 500.0
	grass.far_bake = true
	_own(root, grass)
	grass.data_map = NodePath("../DataMap")

	# The dune plants: lyme grass, marram and sea holly, grown from their makers on load.
	var plants := VegetationField3D.new()
	plants.name = "DunePlants"
	plants.populate_on_ready = false
	_own(root, plants)
	plants.data_map = NodePath("../DataMap")
	plants.weather_map = NodePath("../Weather")

	var cam := Camera3D.new()
	cam.name = "Hero"
	cam.fov = 60.0
	cam.far = 20000.0
	cam.position = Vector3(-300, 9, 330)
	_own(root, cam)
	cam.look_at_from_position(cam.position, Vector3(250, 50, 400))

	var ps := PackedScene.new()
	var err := ps.pack(root)
	if err == OK:
		err = ResourceSaver.save(ps, "res://main.tscn")
	print("BUILD ", "OK" if err == OK else "FAILED %d" % err)
	quit(0 if err == OK else 1)

func _own(parent: Node, n: Node) -> void:
	parent.add_child(n)
	n.owner = parent if parent.owner == null else parent.owner
