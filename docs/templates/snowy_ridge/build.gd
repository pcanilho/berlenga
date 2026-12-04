extends SceneTree
# Builds main.tscn for the snowy ridge template: one node per system, named by its role, with only the settings
# the guide changes. Run once after changing it: godot --headless --path docs/templates/snowy_ridge -s build.gd

func _init() -> void:
	var root := Node3D.new()
	root.name = "SnowyRidge"
	root.set_script(load("res://main.gd"))

	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.shadow_enabled = true
	_own(root, sun)

	# One climate for the snow line, the winter's snowfall and the weather: a cold, snowy upland.
	var climate := ClimateRecipe.new()
	climate.temperature_january = -6.0
	climate.temperature_july = 10.0
	climate.precipitation = 1500.0

	# A low winter sun (the clouds thread's preset), held below freezing so the fresh snow stays powder.
	var clock := SkyClock.new()
	clock.name = "SkyClock"
	clock.latitude = 45.0
	clock.longitude = 0.0
	clock.month = 12
	clock.day = 21
	clock.time_of_day = 15.5
	_own(root, clock)
	clock.sun_light = NodePath("../Sun")

	var weather := WeatherMap3D.new()
	weather.name = "Weather"
	weather.extent = 4096.0
	weather.climate = climate
	weather.transition_time = 0.0
	weather.cloud_regime_from_weather = false
	weather.cloud_cover = 0.3
	weather.humidity = 0.7
	weather.temperature = -6.0
	weather.rain_rate = 0.0
	# The wind that drifts the snow: the snowpack takes its wind from this map.
	weather.wind_speed = 6.0
	_own(root, weather)
	weather.sky_clock = NodePath("../SkyClock")
	weather.sun_light = NodePath("../Sun")

	var env := Environment.new()
	var sky := Sky.new()
	var sky_mat := WeatherSkyMaterial.new()
	# No aircraft contrails: a straight streak across a mountain sky reads as a fault in a still.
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

	# The ridge (the terrain thread's setup): rock lifted everywhere and a raised guide line along the crest.
	var terrain := TerrainGenerator3D.new()
	terrain.name = "Terrain"
	terrain.size = Vector2(2048, 2048)
	terrain.seed = 11
	terrain.base_uplift = 0.6
	terrain.outlet_edges = TerrainGenerator3D.OUTLET_POSITIVE_Z
	terrain.dunes_enabled = false
	# Frozen ground: no rivers or lakes built on load (the winter holds its water as snow).
	terrain.water_on_ready = false
	terrain.climate_recipe = climate
	_own(root, terrain)
	var ridge := TerrainGuide3D.new()
	ridge.name = "Ridge"
	ridge.mode = TerrainGuide3D.MODE_RAISE
	ridge.width = 600.0
	ridge.strength = 1.0
	var rc := Curve3D.new()
	for p in [Vector3(-1000, 0, -300), Vector3(-400, 0, -150), Vector3(200, 0, -250), Vector3(1000, 0, -50)]:
		rc.add_point(p)
	ridge.curve = rc
	_own(terrain, ridge)

	# One ground material for the landscape and the rocks' footing; it also lays the snowpack on the ground.
	var ground_mat := TerrainMaterial3D.new()
	var ground := Landscape3D.new()
	ground.name = "Ground"
	ground.material = ground_mat
	_own(root, ground)
	ground.source = NodePath("../Terrain")

	# Granite outcrops, boulders and scree from the generated ground, streamed round the camera.
	var rocks := RockField3D.new()
	rocks.name = "Rocks"
	rocks.rock_type = RockGenerator.ROCK_GRANITE
	# Granite has no beds: without this the terrain's soft strata turn part of the wall into bedded columns.
	rocks.use_strata = false
	rocks.ground_material = ground_mat
	rocks.live_rockfall = false
	rocks.rockfall_dust = false
	_own(root, rocks)
	rocks.generator = NodePath("../Terrain")

	# What the winter reads: the climate's precipitation over the ground, baked from the generated terrain.
	var data := TerrainDataMap3D.new()
	data.name = "DataMap"
	data.size = 3072.0
	data.climate_recipe = climate
	_own(root, data)
	data.height_source = NodePath("../Terrain")
	data.geology_source = NodePath("../Terrain")

	# The snowpack: a winter baked over the whole map (snow line, lee loading, cornices), and a 1 m near square
	# round the camera where the last storm's fresh snow drifts in the wind.
	var winter := SnowClimate.new()
	winter.recipe = climate
	var snow := SnowCover3D.new()
	snow.name = "Snow"
	snow.extent = 1024.0
	snow.resolution = 1024
	snow.climate = winter
	_own(root, snow)
	snow.height_source = NodePath("../Terrain")
	snow.sun_light = NodePath("../Sun")
	snow.climate_map = NodePath("../DataMap")
	snow.follow_target = NodePath("../Hero")

	# The snow's own geometry near the camera: depth, drifts, sastrugi and footprints as real relief.
	var surface := SnowSurface3D.new()
	surface.name = "SnowSurface"
	_own(root, surface)
	surface.snow_cover = NodePath("../Snow")
	surface.follow_target = NodePath("../Hero")

	# Cornices grown over the lee edges by the baked winter's wind.
	var cornices := SnowCornice3D.new()
	cornices.name = "Cornices"
	_own(root, cornices)
	cornices.follow_target = NodePath("../Hero")

	var cam := Camera3D.new()
	cam.name = "Hero"
	cam.fov = 60.0
	cam.far = 20000.0
	# Down a side valley, 32 m over its floor, looking north up it: the valley walls lead the eye to the crest, and
	# the low December sun from the left throws the near drifts' shadows across the view.
	cam.position = Vector3(200, 85, 900)
	_own(root, cam)
	cam.look_at_from_position(cam.position, Vector3(150, 305, -350))

	var ps := PackedScene.new()
	var err := ps.pack(root)
	if err == OK:
		err = ResourceSaver.save(ps, "res://main.tscn")
	print("BUILD ", "OK" if err == OK else "FAILED %d" % err)
	quit(0 if err == OK else 1)

func _own(parent: Node, n: Node) -> void:
	parent.add_child(n)
	n.owner = parent if parent.owner == null else parent.owner
