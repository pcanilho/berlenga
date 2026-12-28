# The larger features on Mobile against Forward+: the same scene drawn with both, to compare picture by picture
# (docs/bench/mobile_smoke covers the renderer's own features). One subject per launch, for software rendering:
#   hair      BaseMaterial3D's hair shading on spheres, dark to light, beside the same colours without it
#   strands   strand hair (HairGroom, HairMesh) on two heads: straight, and curly
#   impostor  HLOD3D's impostors: detailed shapes replaced by atlases baked with the renderer itself (render_material)
#   terrain   TerrainMaterial3D on a hill: layers by slope and height, and its shadow
#   water     PhysXWaterSurface3D (no PhysX needed) over a sloping bed, with a post through it
#   river     PhysXRiver3D down a stepped channel, between boulders
#   falls     PhysXWaterfalls3D: a sheet over a rock face and a free fall beside it, their spray
#   grass     GrassField3D in the wind, round the camera
#   plants    PlantGenerator's plants in MultiMesh rows, in the wind, and a TreeGenerator tree
#   planted   a shrub, a tree and a bamboo with instanced leaves (Mesh.parts), planted by VegetationField3D: under a
#             MultiMesh the renderer has to draw each plant's parts itself. The shrub is near,
#             the tree far. --far=M metres further away
#   focus     the planted ones before a sky out of focus: far blur must leave the leaves in front of it sharp
#   field     VegetationField3D: thousands of bushes on a slope, near and far forms
#   snow      SnowCover3D and SnowSurface3D over bumps and a box, flakes falling (SnowFall3D)
#   rain      RainFall3D over a wet floor and a pane of glass, with WeatherMap3D
#   haze      WeatherMap3D's rain and air haze over dark walls 25 m to 1.6 km away (--streaks draws the rain too). Where
#             the renderer draws no volumetric fog it also checks that the environment's fog holds the whole extinction
#   clear     see-through cards in the sun, before the sky and the ground
#   lightning WeatherLightning3D: a ground flash over posts at the frame of its first stroke, --strike=M metres away
#             (default 120: an omni light; past 400 a directional one), with --night
#   sky       WeatherSkyMaterial: broken clouds, their shadows on the ground, haze
# godot --path docs/bench/mobile_parity --rendering-driver vulkan --rendering-method mobile --fixed-fps 30 -- [options]
#   --subject=NAME   one of the above (default hair)
#   --frames=N       frames before the still (default 20, planted and focus 8)
#   --night          an omni and a spot light instead of the sun
#   --no-state       rendering/gpu_driven/instance_state off: the wind worked out in every vertex
#   --path-traced    Forward+: path traced, 4 samples, without what does not repeat to the bit; grass is sparser
#   --no-blade-state  GrassField3D.blade_state off: each blade vertex works out its pose and colour itself
#   --out=FILE.png   the still
extends Node3D

var _args := {}
var _frame := 0
var _hlod: Node3D
var _cam: Camera3D
var _world_env: Environment
var _sun: DirectionalLight3D
var _weather_map: Node3D
var _lightning: Node3D
var _failed := false


func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if _args.has("no-state"):
		ProjectSettings.set_setting("rendering/gpu_driven/instance_state", false)
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 0.4
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	if _args.has("path-traced"):
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false)
		ProjectSettings.set_setting("rendering/pathtracing/inline_shadow_rays_auto", false)
		ProjectSettings.set_setting("rendering/pathtracing/shadow_transmittance_roulette", 0.0)
		env.pathtracing_enabled = true
		env.pathtracing_samples_per_pixel = 4
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	if _args.has("night"):
		env.background_energy_multiplier = 0.05
		var omni := OmniLight3D.new()
		omni.position = Vector3(-1.5, 2.0, 1.5)
		omni.omni_range = 8.0
		omni.shadow_enabled = true
		add_child(omni)
		var spot := SpotLight3D.new()
		spot.look_at_from_position(Vector3(2, 3, 2), Vector3.ZERO)
		spot.spot_range = 10.0
		spot.light_energy = 3.0
		spot.shadow_enabled = true
		add_child(spot)
	else:
		var sun := DirectionalLight3D.new()
		sun.name = "Sun"
		_sun = sun
		sun.rotation_degrees = Vector3(-40, 50, 0)
		sun.shadow_enabled = true
		sun.directional_shadow_max_distance = 100.0
		add_child(sun)
	var cam := Camera3D.new()
	cam.fov = 45.0
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 1.2, 4.0), Vector3(0, 0.2, 0))
	_cam = cam
	_world_env = env
	match _arg("subject", "hair"):
		"river":
			cam.look_at_from_position(Vector3(5, 5.5, 13), Vector3(0, 0, 0))
			_river()
		"falls":
			cam.look_at_from_position(Vector3(2, 5, 24), Vector3(0, 6, 0))
			_falls()
		"grass":
			cam.look_at_from_position(Vector3(0, 0.8, 4), Vector3(0, 0.2, 0))
			_grass()
		"plants":
			cam.look_at_from_position(Vector3(0, 1.5, 6), Vector3(0, 0.8, 0))
			_plants()
		"planted":
			cam.look_at_from_position(Vector3(0, 2.0, 8.0 + float(_arg("far", "0"))), Vector3(0, 2.8, 0))
			_planted()
		"focus":
			cam.look_at_from_position(Vector3(0, 2.0, 8.0), Vector3(0, 2.8, 0))
			_planted()
			var attributes := CameraAttributesPractical.new()
			attributes.dof_blur_far_enabled = true
			attributes.dof_blur_far_distance = 40.0
			attributes.dof_blur_far_transition = 40.0
			attributes.dof_blur_amount = 0.08
			cam.attributes = attributes
		"field":
			cam.look_at_from_position(Vector3(0, 1.0, 9), Vector3(0, -0.2, 0))
			_field()
		"snow":
			cam.look_at_from_position(Vector3(0, 2.0, 7), Vector3(0, 0.3, 0))
			_snow()
		"rain":
			_rain()
		"haze":
			cam.look_at_from_position(Vector3(0, 3, 0), Vector3(0, 6, -100))
			_haze()
		"clear":
			cam.look_at_from_position(Vector3(0, 1.2, 5.0), Vector3(0, 1.3, 0))
			_clear()
		"lightning":
			cam.look_at_from_position(Vector3(0, 2.0, 12), Vector3(0, 6, -20))
			_lightning_strike()
		"sky":
			_sky()
		"hair":
			_hair()
		"strands":
			cam.look_at_from_position(Vector3(0, 0.35, 0.75), Vector3(0, 0.2, 0))
			_strands()
		"impostor":
			cam.look_at_from_position(Vector3(0, 6, 60), Vector3(0, 1, 0))
			cam.fov = 12.0
			_impostor()
		"terrain":
			cam.look_at_from_position(Vector3(0, 7, 16), Vector3(0, 1, 0))
			_terrain()
		"water":
			cam.look_at_from_position(Vector3(0, 2.5, 7), Vector3(0, 0, 0))
			_water()


func _mesh(mesh: Mesh, material: Material, at: Vector3) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.material_override = material
	mi.position = at
	add_child(mi)
	return mi


func _floor(size: float, y: float) -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2(size, size)
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.5, 0.5, 0.5)
	_mesh(plane, m, Vector3(0, y, 0))


func _hair() -> void:
	_floor(12, -0.5)
	for i in 4:
		for row in 2:
			var m := StandardMaterial3D.new()
			m.hair_enabled = row == 0
			m.hair_color_mode = BaseMaterial3D.HAIR_COLOR_MELANIN
			m.hair_melanin = 0.1 + 0.27 * i
			m.albedo_color = Color(0.5, 0.35, 0.2)
			m.roughness = 0.4
			_mesh(SphereMesh.new(), m, Vector3(i * 1.1 - 1.65, 0.0, -1.2 * row))


func _strands() -> void:
	_floor(4, 0.0)
	var scalp := Image.create(4, 64, false, Image.FORMAT_L8)
	for y in 64:
		for x in 4:
			scalp.set_pixel(x, y, Color.WHITE if y < 27 else Color.BLACK)
	for i in 2:
		var head := SphereMesh.new()
		head.radius = 0.1
		head.height = 0.22
		var skin := StandardMaterial3D.new()
		skin.albedo_color = Color(0.8, 0.6, 0.5)
		var at := Vector3(i * 0.4 - 0.2, 0.24, 0)
		_mesh(head, skin, at)
		var groom := HairGroom.new()
		groom.grow_on_mesh(head, 0, 1500, 0.26 if i == 0 else 0.12, 12, scalp, Vector3(0, 0.11, -0.03), 0.8, 0.7 if i == 0 else 0.15, 0.0 if i == 0 else 0.006, 0.0 if i == 0 else 45.0, 0.04, 7 + i)
		var strands := HairMesh.new()
		strands.groom = groom
		strands.root_width = 0.0015
		strands.tip_width = 0.0008
		var m := StandardMaterial3D.new()
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
		m.hair_enabled = true
		m.hair_color_mode = BaseMaterial3D.HAIR_COLOR_MELANIN
		m.hair_melanin = 0.25 + 0.6 * i
		m.hair_direction = BaseMaterial3D.HAIR_DIRECTION_STRANDS
		_mesh(strands, m, at)


func _impostor() -> void:
	_floor(80, 0.0)
	_hlod = ClassDB.instantiate("HLOD3D")
	_hlod.cell_size = 64.0
	_hlod.distance = 20.0
	_hlod.levels = 1
	_hlod.impostor_fade = false
	_hlod.keep_instanced = 0
	add_child(_hlod)
	for i in 4:
		var torus := TorusMesh.new()
		torus.inner_radius = 0.5
		torus.outer_radius = 1.2
		torus.rings = 48
		torus.ring_segments = 24
		var ball := SphereMesh.new()
		ball.radius = 1.2
		ball.height = 2.4
		var m := StandardMaterial3D.new()
		m.albedo_color = [Color(0.8, 0.2, 0.1), Color(0.2, 0.6, 0.2), Color(0.8, 0.8, 0.8), Color(0.9, 0.7, 0.2)][i]
		m.metallic = 1.0 if i == 3 else 0.0
		m.roughness = 0.4
		var mi := MeshInstance3D.new()
		mi.mesh = torus if i % 2 == 0 else ball
		mi.material_override = m
		mi.position = Vector3(i * 3.0 - 4.5, 1.6, 0)
		mi.rotation_degrees = Vector3(60, 30 * i, 0)
		_hlod.add_child(mi)


func _noise(from: Color, to: Color, noise_seed: int) -> Texture2D:
	var img := Image.create(64, 64, false, Image.FORMAT_RGB8)
	var rng := RandomNumberGenerator.new()
	rng.seed = noise_seed
	for y in 64:
		for x in 64:
			img.set_pixel(x, y, from.lerp(to, rng.randf()))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _terrain() -> void:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var n := 48
	for z in n + 1:
		for x in n + 1:
			var p := Vector2(x, z) / n * 24.0 - Vector2(12, 12)
			st.set_uv(Vector2(x, z) / n)
			st.add_vertex(Vector3(p.x, 4.0 * exp(-p.length_squared() / 18.0) + 0.3 * sin(p.x) * cos(p.y * 1.3), p.y))
	for z in n:
		for x in n:
			var a := z * (n + 1) + x
			for i in [a, a + 1, a + n + 1, a + 1, a + n + 2, a + n + 1]:
				st.add_index(i)
	st.generate_normals()
	st.generate_tangents()
	var m := TerrainMaterial3D.new()
	var colors := [Color(0.45, 0.42, 0.4), Color(0.5, 0.45, 0.38), Color(0.35, 0.22, 0.12), Color(0.6, 0.55, 0.4)]
	var i := 0
	for layer in ["rock", "scree", "soil", "alluvium"]:
		var l := TerrainMaterialLayer.new()
		l.albedo_texture = _noise(colors[i] * 0.7, colors[i] * 1.3, i + 1)
		m.set(layer + "_layer", l)
		i += 1
	_mesh(st.commit(), m, Vector3.ZERO)
	_mesh(BoxMesh.new(), StandardMaterial3D.new(), Vector3(5, 1.2, 5))


func _water() -> void:
	var bed := BoxMesh.new()
	bed.size = Vector3(24, 1, 24)
	var m := StandardMaterial3D.new()
	m.albedo_texture = _noise(Color(0.75, 0.65, 0.5), Color(0.45, 0.4, 0.3), 3)
	m.uv1_scale = Vector3(6, 6, 6)
	var slope := _mesh(bed, m, Vector3(0, -1.5, 0))
	slope.rotation_degrees = Vector3(6, 0, 0)
	var post := CylinderMesh.new()
	post.top_radius = 0.2
	post.bottom_radius = 0.2
	post.height = 4.0
	var red := StandardMaterial3D.new()
	red.albedo_color = Color(0.8, 0.2, 0.1)
	_mesh(post, red, Vector3(1.0, 0, 1))
	var water: Node3D = ClassDB.instantiate("PhysXWaterSurface3D")
	water.live_flow = false
	water.crest_sheets = false
	water.crest_spray = false
	water.shore_spray = false
	water.impact_spray = false
	for a in _args: # --node:PROPERTY=VALUE
		if a.begins_with("node:"):
			water.set(a.trim_prefix("node:"), str_to_var(_args[a]))
	add_child(water)


# A ground with height(x, z), drawn and solid, as the nodes that ask a height_source want it.
class Ground:
	extends StaticBody3D
	var height: Callable
	var falls: Array = []

	func get_height(p: Vector3) -> float:
		return height.call(p.x, p.z)

	func get_waterfalls() -> Array:
		return falls


func _ground(size: float, cells: int, height: Callable, material: Material) -> Ground:
	var ground := Ground.new()
	ground.name = "Ground"
	ground.height = height
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	for z in cells + 1:
		for x in cells + 1:
			var p := (Vector2(x, z) / cells - Vector2(0.5, 0.5)) * size
			st.set_uv(p)
			st.add_vertex(Vector3(p.x, height.call(p.x, p.y), p.y))
	for z in cells:
		for x in cells:
			var a := z * (cells + 1) + x
			for i in [a, a + 1, a + cells + 1, a + 1, a + cells + 2, a + cells + 1]:
				st.add_index(i)
	st.generate_normals()
	st.generate_tangents()
	var mi := MeshInstance3D.new()
	mi.mesh = st.commit()
	mi.material_override = material
	ground.add_child(mi)
	var shape := CollisionShape3D.new()
	shape.shape = mi.mesh.create_trimesh_shape()
	ground.add_child(shape)
	add_child(ground)
	return ground


func _earth() -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_texture = _noise(Color(0.4, 0.33, 0.24), Color(0.25, 0.2, 0.14), 5)
	m.uv1_scale = Vector3(0.25, 0.25, 0.25)
	return m


func _river_height(x: float, z: float) -> float:
	var bed := -0.08 * z - 0.9 * smoothstep(-1.0, 1.0, z)
	return bed + 1.6 * smoothstep(2.0, 6.0, absf(x))


func _river() -> void:
	_ground(40.0, 80, _river_height, _earth())
	for at in [Vector2(-0.8, 4), Vector2(1.0, -3)]:
		var ball := SphereMesh.new()
		ball.radius = 0.6
		ball.height = 1.2
		_mesh(ball, _earth(), Vector3(at.x, _river_height(at.x, at.y) + 0.2, at.y))
	var river: Node3D = ClassDB.instantiate("PhysXRiver3D")
	var curve := Curve3D.new()
	for i in 19:
		var z := i * 2.0 - 18.0
		curve.add_point(Vector3(0, _river_height(0, z), z))
	river.curve = curve
	river.default_width = 5.0
	river.discharge = 4.0
	add_child(river)


# A slope the sheet runs down on the left, a wall the free fall leaves on the right.
func _falls_height(x: float, z: float) -> float:
	return 12.0 * (1.0 - smoothstep(-1.5, 1.5 if x < 0.0 else -1.0, z))


func _falls() -> void:
	var ground := _ground(40.0, 80, _falls_height, _earth())
	for i in 2:
		var x := -5.0 if i == 0 else 5.0
		var top := Vector3(x, 12.0, -1.5)
		var bottom := Vector3(x, 0.0, 1.5)
		var lip := PackedVector3Array()
		var share := PackedFloat32Array()
		var profile := PackedVector3Array()
		for k in 13:
			var out := k * 0.25
			profile.append(Vector3(out, _falls_height(x, -1.5 + out) - 12.0, 0))
		for k in 9:
			lip.append(top + Vector3(k * 0.5 - 2.0, 0, 0))
			share.append(1.0 / 9.0)
		ground.falls.append({"id": "fall%d" % i, "type": "sheet" if i == 0 else "plunge", "top": top, "bottom": bottom, "height": 12.0, "discharge": 3.0, "direction": Vector3(0, 0, 1), "lip_points": lip, "lip_share": share, "lip_width": 4.0, "face_profiles": [profile, profile, profile], "ledges": []})
	var falls: Node3D = ClassDB.instantiate("PhysXWaterfalls3D")
	falls.name = "Falls"
	falls.source = NodePath("../Ground")
	add_child(falls)
	falls.rebuild()
	if falls.get_contact_falls().size() != 1 or falls.get_plunge_falls().size() != 1:
		push_error("MOBILE_PARITY falls: expected one sheet and one free fall")
		_failed = true


func _grass() -> void:
	_ground(24.0, 24, func(x: float, z: float) -> float: return 0.1 * sin(x) * cos(z), _earth())
	var grass := GrassField3D.new()
	grass.fallback_wind = Vector2(3, 1)
	grass.radius = 6.0 if _args.has("path-traced") else 12.0
	grass.density = 80.0 if _args.has("path-traced") else 300.0
	grass.blade_state = not _args.has("no-blade-state")
	add_child(grass)


func _plants() -> void:
	_floor(30, 0.0)
	var gen := PlantGenerator.new()
	for row in 3:
		gen.preset = row * 4
		gen.apply_preset_colors()
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_custom_data = true
		mm.mesh = gen.generate()
		mm.instance_count = 100
		for i in 100:
			mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, i * 2.4), Vector3((i % 20) * 0.35 - 3.3, 0, 2.5 - row * 1.6 - (i / 20) * 0.3)))
			mm.set_instance_custom_data(i, Color(0.5, 0.0, 0.5, 0.5)) # y 0: no far thinning
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		add_child(mmi)
	var tree := TreeGenerator.new()
	tree.preset = 1
	_mesh(tree.generate(), null, Vector3(-1, 0, -14))


# A tree or shrub species' far mesh, and its near one with instanced shoots, built at once here: a field asks for it in the
# background, which would finish at another frame every launch.
func _planted_woody(one: PlantSpecies, made: PlantSpecies) -> void:
	one.meshes = made.meshes
	var source: TreeGenerator = made.near_mesh_source
	var near: Mesh = null
	while near == null:
		near = source.request_near_mesh(made.near_mesh_key, 0)
		RenderingServer.force_sync() # The build asks it for shaders from its own thread.
		OS.delay_msec(5)
	one.near_meshes = [near]
	one.near_range = 11.0


func _planted() -> void:
	_ground(24.0, 12, func(_x: float, _z: float) -> float: return 0.0, _earth())
	var map := TerrainDataMap3D.new()
	map.name = "Map"
	map.size = 24.0
	map.resolution = 24
	map.bake_on_ready = false
	add_child(map)
	map.height_source = NodePath("../Ground")
	map.bake()
	var species: Array[PlantSpecies] = []
	for name: String in ["shrub", "tree", "bamboo"]:
		var one := PlantSpecies.new()
		match name:
			"shrub":
				_planted_woody(one, TreeGenerator.make_shrub_species(TreeGenerator.PRESET_HAZEL, TreeGenerator.SHRUB_MATURE, 1))
			"tree":
				var tree := TreeGenerator.new()
				tree.preset = TreeGenerator.PRESET_ROWAN
				_planted_woody(one, tree.make_species(false, 1))
			"bamboo":
				var gen := PlantGenerator.new()
				gen.preset = PlantGenerator.PRESET_BAMBOO
				gen.apply_preset_colors()
				one.meshes = [gen.generate()]
		var records := PackedInt32Array()
		for mesh: ArrayMesh in one.meshes + one.near_meshes:
			var count := 0
			for part: MultiMesh in mesh.parts:
				count += part.instance_count
			records.push_back(count)
		print("PLANTED %s part records=%s" % [name, records])
		if records[-1] == 0:
			push_error("MOBILE_PARITY planted: %s has no instanced parts" % name)
			_failed = true
		one.density = 0.02
		species.push_back(one)
	var biome := Biome.new()
	biome.species = species
	var field := VegetationField3D.new()
	field.far_volume = false
	field.populate_on_ready = false
	field.biome = biome
	field.seed = 20 # One shrub, one tree and a few bamboos, spread over the view.
	add_child(field)
	field.data_map = NodePath("../Map")
	field.populate()
	RenderingServer.global_shader_parameter_set("grass_wind", Vector4(5.0, 1.5, 0.12, 0.0))
	var placed := PackedInt32Array()
	for i in species.size():
		placed.push_back(field.get_placements(i).size())
	print("PLANTED shrubs, trees, bamboos %s" % placed)
	if placed.has(0):
		push_error("MOBILE_PARITY planted: a species was not planted")
		_failed = true


func _field_height(x: float, z: float) -> float:
	return -0.08 * z + 0.4 * sin(x * 0.3)


func _field() -> void:
	_ground(120.0, 60, _field_height, _earth())
	var map := TerrainDataMap3D.new()
	map.name = "Map"
	map.size = 120.0
	map.resolution = 120
	map.bake_on_ready = false
	add_child(map)
	map.height_source = NodePath("../Ground")
	map.bake()
	var field := VegetationField3D.new()
	field.far_volume = false
	field.populate_on_ready = false
	var gen := PlantGenerator.new()
	gen.preset = 8
	gen.apply_preset_colors()
	var bush := PlantSpecies.new()
	bush.meshes = [gen.generate()]
	bush.density = 1.5
	var biome := Biome.new()
	biome.species = [bush]
	field.biome = biome
	add_child(field)
	field.data_map = NodePath("../Map")
	field.populate()
	print("FIELD %d plants" % field.get_plant_count())


func _snow_height(x: float, z: float) -> float:
	return 0.25 * sin(x * 0.9) * cos(z * 0.7)


func _snow() -> void:
	_ground(48.0, 96, _snow_height, _earth())
	var box := StaticBody3D.new()
	var box_mesh := MeshInstance3D.new()
	box_mesh.mesh = BoxMesh.new()
	box.add_child(box_mesh)
	var shape := CollisionShape3D.new()
	shape.shape = BoxShape3D.new()
	box.add_child(shape)
	box.position = Vector3(1.5, 0.5, 1.0)
	add_child(box)
	var cover := SnowCover3D.new()
	cover.name = "SnowCover3D"
	cover.extent = 48.0
	cover.resolution = 96
	cover.height_source = NodePath("../Ground")
	cover.sun_light = NodePath("../Sun")
	cover.update_rate = 0.0001
	add_child(cover)
	cover.refresh_heights()
	cover.add_snow(45.0, 150.0) # 0.3 m
	var surface := SnowSurface3D.new()
	surface.snow_cover = NodePath("../SnowCover3D")
	surface.extent = 32.0
	add_child(surface)
	var flakes := SnowFall3D.new()
	flakes.snowfall_rate_override = 3.0
	add_child(flakes)


func _weather(cloud_cover: float, rain: float) -> void:
	var weather := WeatherMap3D.new()
	weather.name = "Weather"
	weather.extent = 4096.0
	weather.resolution = 64
	weather.cloud_cover = cloud_cover
	weather.rain_rate = rain
	weather.wind_speed = 4.0
	add_child(weather)
	weather.snap_to_settings()
	weather.advance(600.0)
	_weather_map = weather


func _rain() -> void:
	var m := _earth()
	m.wetness_enabled = true
	_ground(24.0, 24, func(x: float, z: float) -> float: return 0.05 * sin(x) * cos(z), m)
	var glass := StandardMaterial3D.new()
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	glass.albedo_color = Color(1, 1, 1, 0.15)
	glass.roughness = 0.0
	glass.wetness_enabled = true
	var pane := BoxMesh.new()
	pane.size = Vector3(1.2, 1.2, 0.02)
	_mesh(pane, glass, Vector3(-0.8, 0.8, 1.0))
	_mesh(SphereMesh.new(), m, Vector3(1.0, 0.5, 0))
	_weather(0.8, 10.0)
	var rain := RainFall3D.new()
	rain.rainfall_rate_override = 10.0
	add_child(rain)


# See-through cards before the sky and before the ground, in the sun: a plain one, one the depth pre-pass draws in part,
# and glass. None of them may take a shadow that belongs to what is behind it.
func _clear() -> void:
	_floor(30, 0.0)
	var ramp := GradientTexture2D.new()
	ramp.gradient = Gradient.new()
	ramp.gradient.set_color(0, Color(1, 1, 1, 1))
	ramp.gradient.set_offset(0, 0.4)
	ramp.gradient.set_color(1, Color(1, 1, 1, 0.2))
	var card := QuadMesh.new()
	card.size = Vector2(0.9, 2.2)
	for i in 3:
		var m := StandardMaterial3D.new()
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS if i == 1 else BaseMaterial3D.TRANSPARENCY_ALPHA
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
		m.albedo_color = Color(1, 1, 1, 0.25) if i == 2 else Color(0.9, 0.9, 0.9, 1.0)
		m.roughness = 0.1 if i == 2 else 1.0
		if i < 2:
			m.albedo_texture = ramp
		_mesh(card, m, Vector3(i * 1.3 - 1.3, 1.5, 0)).rotation.y = 0.5


# Rain haze with distance: dark walls on open ground, 25 m to 1.6 km away.
func _haze() -> void:
	_cam.far = 4000.0
	var plane := PlaneMesh.new()
	plane.size = Vector2(8000, 8000)
	_mesh(plane, _earth(), Vector3.ZERO)
	var dark := StandardMaterial3D.new()
	dark.albedo_color = Color(0.03, 0.03, 0.03)
	for i in 7:
		var d := 25.0 * pow(2.0, i)
		var wall := BoxMesh.new()
		wall.size = Vector3(0.12 * d, 0.3 * d, 1.0)
		_mesh(wall, dark, Vector3((i - 3) * 0.17 * d, 0.1 * d, -d))
	_weather(0.8, 10.0)
	var rain := RainFall3D.new()
	rain.rainfall_rate_override = 10.0
	rain.visible = _args.has("--streaks") # they fall in other places each launch
	add_child(rain)


func _lightning_strike() -> void:
	_cam.far = 4000.0
	_ground(200.0, 40, func(_x: float, _z: float) -> float: return 0.0, _earth())
	for i in 9:
		var post := BoxMesh.new()
		post.size = Vector3(0.6, 3.0 + (i % 3), 0.6)
		_mesh(post, _earth(), Vector3(i * 2.5 - 10.0, 0.5 * post.size.y, -4.0 - 5.0 * (i % 2)))
	_weather(0.9, 0.0)
	_lightning = WeatherLightning3D.new()
	_lightning.enabled = false # only the flash asked for
	_lightning.thunder_enabled = false
	add_child(_lightning)


func _sky() -> void:
	var plane := PlaneMesh.new()
	plane.size = Vector2(20000, 20000)
	_mesh(plane, _earth(), Vector3.ZERO)
	_cam.far = 60000.0
	_cam.look_at_from_position(Vector3(0, 60, 0), Vector3(0, 160, -1000))
	_world_env.sky.sky_material = WeatherSkyMaterial.new()
	_world_env.sky.process_mode = Sky.PROCESS_MODE_REALTIME
	_weather(0.45, 0.0)


func _check_haze() -> void:
	var froxels := RenderingServer.get_current_rendering_method() == "forward_plus" or bool(ProjectSettings.get_setting_with_override("rendering/environment/volumetric_fog/mobile/enabled"))
	var want: float = _weather_map.get_precipitation_extinction_at(_cam.global_position)
	print("HAZE volumetric fog %s, extinction %.6f /m, in the environment's fog %.6f /m" % [froxels, want, _world_env.fog_density])
	# 5%: the rain's splash round the camera is a small layer of its own, which only volumetric fog draws.
	if want <= 0.0 or _world_env.volumetric_fog_enabled != froxels or (not froxels and absf(_world_env.fog_density - want) > 0.05 * want):
		push_error("MOBILE_PARITY haze: the fog the renderer draws does not hold the weather's extinction")
		_failed = true


func _process(_delta: float) -> void:
	_frame += 1
	if _frame == 3 and _hlod:
		_hlod.bake()
		print("HLOD ", _hlod.get_stats())
	if _frame < int(_arg("frames", "8" if _arg("subject", "hair") in ["planted", "focus"] else "20")):
		return
	if _lightning:
		if _lightning.get_strike_count() == 0:
			_lightning.strike(Vector3(20, 0, -float(_arg("strike", "120"))))
			return
		if _lightning.get_flash_brightness() < 0.05:
			return
		print("LIGHTNING brightness %.3f" % _lightning.get_flash_brightness())
	set_process(false)
	if _arg("subject", "hair") == "haze":
		_check_haze()
	await RenderingServer.frame_post_draw
	var err := get_viewport().get_texture().get_image().save_png(_arg("out", "user://parity.png"))
	print("MOBILE_PARITY done err=%d" % (ERR_BUG if _failed and err == OK else err))
	get_tree().quit()
