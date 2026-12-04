extends SceneTree
# Builds main.tscn for the river valley template: one node per system, named by its role, with only the settings
# the guide changes. Run once after changing it: godot --headless --path docs/templates/river_valley -s build.gd

func _init() -> void:
	var root := Node3D.new()
	root.name = "RiverValley"
	root.set_script(load("res://main.gd"))

	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.shadow_enabled = true
	_own(root, sun)

	# One climate for the rivers, the weather and the plants: a mild, wet temperate valley.
	var climate := ClimateRecipe.new()
	climate.temperature_january = 1.0
	climate.temperature_july = 17.0
	climate.precipitation = 1100.0

	var clock := SkyClock.new()
	clock.name = "SkyClock"
	clock.latitude = 45.0
	clock.longitude = 0.0
	clock.month = 6
	clock.day = 21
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

	# The valley (the terrain thread's smallest setup): rock lifted everywhere, the sea along the +z edge as the
	# only outlet so a trunk river drains the map into it, and a lowered guide line where the valley runs.
	var terrain := TerrainGenerator3D.new()
	terrain.name = "Terrain"
	terrain.size = Vector2(2048, 2048)
	terrain.seed = 7
	terrain.base_uplift = 0.6
	terrain.outlet_edges = 0
	terrain.ocean_edges = TerrainGenerator3D.OUTLET_POSITIVE_Z
	terrain.water_river_min_area = 200000.0
	terrain.glacial_enabled = false
	terrain.dunes_enabled = false
	terrain.climate_recipe = climate
	terrain.river_month = 5
	_own(root, terrain)
	var valley := TerrainGuide3D.new()
	valley.name = "Valley"
	valley.mode = TerrainGuide3D.MODE_LOWER
	valley.width = 400.0
	valley.strength = 0.2
	var vc := Curve3D.new()
	for p in [Vector3(-150, 0, -1000), Vector3(120, 0, -450), Vector3(-80, 0, 150), Vector3(60, 0, 1000)]:
		vc.add_point(p)
	valley.curve = vc
	_own(terrain, valley)
	# The land upstream, beyond the map's -z edge: 150 km2 of mountains draining in at the valley head. A 2 km map's
	# own catchment only feeds brooks under a metre wide (width = 7 * discharge^0.5); with the upstream land the
	# trunk river carries a few cubic metres a second and runs some 10-15 m wide, as a mountain river this size does.
	var upstream := Marker3D.new()
	upstream.name = "Upstream"
	upstream.position = Vector3(-150, 0, -1000)
	upstream.set_meta("area", 150.0)
	_own(terrain, upstream)
	terrain.inflows = [NodePath("Upstream")]

	# Ground layers by slope (soil and sward on the floor and lower slopes, rock past 40-50 degrees) rather than by
	# the generator's geology, which reads this young, steep valley as thin-soiled rock almost everywhere.
	var ground_mat := TerrainMaterial3D.new()
	ground_mat.geology_enabled = false
	var ground := Landscape3D.new()
	ground.name = "Ground"
	ground.material = ground_mat
	_own(root, ground)
	ground.source = NodePath("../Terrain")

	# What the plants read: wetness, distance to water, soil and climate, baked from the generated ground.
	var data := TerrainDataMap3D.new()
	data.name = "DataMap"
	data.size = 3072.0
	data.climate_recipe = climate
	_own(root, data)
	data.height_source = NodePath("../Terrain")
	data.geology_source = NodePath("../Terrain")

	# The sward on the valley floor and lower slopes: blades near the camera, a baked far shell and a ground tint
	# so it still reads as grass from far off.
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

	# The bank plants: alder carr and floodplain willows along the river and the stream-bank herbs, grown from their makers on load.
	var plants := VegetationField3D.new()
	plants.name = "BankPlants"
	plants.populate_on_ready = false
	_own(root, plants)
	plants.data_map = NodePath("../DataMap")
	plants.weather_map = NodePath("../Weather")

	var cam := Camera3D.new()
	cam.name = "Hero"
	cam.fov = 60.0
	cam.far = 20000.0
	cam.position = Vector3(12, 56, -95)
	_own(root, cam)
	cam.look_at_from_position(cam.position, Vector3(105, 52.5, -416))

	var ps := PackedScene.new()
	var err := ps.pack(root)
	if err == OK:
		err = ResourceSaver.save(ps, "res://main.tscn")
	print("BUILD ", "OK" if err == OK else "FAILED %d" % err)
	quit(0 if err == OK else 1)

func _own(parent: Node, n: Node) -> void:
	parent.add_child(n)
	n.owner = parent if parent.owner == null else parent.owner
