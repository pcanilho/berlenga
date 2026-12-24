extends SceneTree
# The sky reads the textures WeatherMap3D gives its material (the cover map's two bakes, the light grid, the shadow map
# and the others) until the next ones come, up to a push later. A texture freed in between reads as white: clouds over
# the whole sky for a quarter of a second, and squares of them in the reprojected history, each time the weather was
# stopped (docs/ideas/clouds.md, "The sky holds the textures it reads"). This runs the weather, stops it and starts it
# again, and asks every frame that each texture the material was given is alive, those the cells' table copied from it
# too, and that the table is of the evolve the sky has: with another one the sky works each cell out itself, several
# times slower. Every second time the weather's state is pushed every frame too, as a script may. No sky is drawn, so it
# takes a minute at most.
#
#   godot --path docs/bench/weather --script res://held_textures.gd    (needs a renderer; lavapipe will do)

const SAMPLERS: Array[StringName] = [&"cloud_cover_map_a", &"cloud_cover_map_b", &"cloud_light_grid", &"cloud_light_grid_prev", &"cloud_skip_grid", &"atmo_cloud_shadow_map", &"cloud_wave_field", &"cloud_lake_field"]
const STOPS := 4
const WAIT := 1200 # frames at most for the cover map's pair

var weather: WeatherMap3D
var sky_material := WeatherSkyMaterial.new()
var looked := {} # sampler: textures looked at, one a frame
var freed := {} # sampler: of those, freed ones
var table: ShaderMaterial # the cells' table (WeatherMap3D.cloud_cell_table), once it is made
var table_frames := 0
var table_late := 0 # frames the table was of another evolve than the sky
var pushing := false # a script pushes the weather's state every frame
var pairs := 0 # stops made while the sky read two different bakes, which is what the fault needs

func _init() -> void:
	_run.call_deferred()

func _run() -> void:
	Engine.max_fps = 40
	root.disable_3d = true
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = sky_material
	var world := WorldEnvironment.new()
	world.environment = env
	root.add_child(world)
	var camera := Camera3D.new()
	root.add_child(camera)
	weather = WeatherMap3D.new()
	weather.extent = 8192.0
	weather.resolution = 64
	weather.cloud_cover = 0.4
	root.add_child(weather)
	for stop in STOPS:
		pushing = stop % 2 == 1
		weather.time_scale = 1.0
		for i in WAIT:
			await _look()
			if _given(&"cloud_cover_map_a") != _given(&"cloud_cover_map_b"):
				pairs += 1
				break
		weather.time_scale = 0.0
		for i in 60:
			await _look()
	var ok := pairs == STOPS
	print("%s the weather was stopped with two bakes in the sky, %d of %d times" % ["PASS" if ok else "FAIL", pairs, STOPS])
	var on_time := table_frames > 0 and table_late == 0
	ok = ok and on_time
	print("%s the cells' table was late in %d of %d frames" % ["PASS" if on_time else "FAIL", table_late, table_frames])
	for sampler: String in looked:
		var bad: int = freed.get(sampler, 0)
		ok = ok and bad == 0
		print("%s %s: freed in %d of %d frames" % ["PASS" if bad == 0 else "FAIL", sampler, bad, looked[sampler]])
	print("HELD_TEXTURES_RESULT ", "PASS" if ok else "FAIL")
	quit(0 if ok else 1)

func _given(p_sampler: StringName, p_material: Material = sky_material) -> RID:
	var given: Variant = RenderingServer.material_get_param(p_material.get_rid(), p_sampler)
	return given if given is RID else RID()

func _look() -> void:
	await process_frame
	# A push from _process, as a game that animates a light's settings makes: the sky moves on to the newest textures
	# while the copies of its parameters are those of the step before.
	if pushing:
		weather.town_direct_share = weather.town_direct_share
	for sampler in SAMPLERS:
		_look_at(sampler, _given(sampler))
	if table == null:
		for child in weather.get_children(true):
			if child.name == &"CloudCellTable":
				table = child.get_child(0).material
		return
	# With the map off the table keeps the last ones by name, and does not read them.
	if RenderingServer.material_get_param(table.get_rid(), &"cloud_cover_map_info").z > 0.5:
		for sampler: StringName in [&"cloud_cover_map_a", &"cloud_cover_map_b"]:
			_look_at("the table's %s" % sampler, _given(sampler, table))
	var info: Vector4 = RenderingServer.material_get_param(sky_material.get_rid(), &"cloud_cell_table_info")
	if pushing:
		return # such a push brings a newer evolve than the table's
	table_frames += 1
	if info.w != RenderingServer.material_get_param(sky_material.get_rid(), &"cloud_evolve"):
		table_late += 1

func _look_at(p_name: String, p_texture: RID) -> void:
	if p_texture.is_valid():
		looked[p_name] = looked.get(p_name, 0) + 1
		if not RenderingServer.texture_get_rd_texture(p_texture).is_valid():
			freed[p_name] = freed.get(p_name, 0) + 1
