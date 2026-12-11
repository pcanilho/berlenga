extends Node3D
# Neutral showcase scenes for the README. Args after --:
# --shot=city|lights|plaza|room|canopy|textures|glass|far|night|physx|fluid|tearing|campfire|smokewall|smokelamp --spp=N --rr --out=path.png --frames=N --far=N --raster
# --set=setting:value (project setting, e.g. --set=rendering/camera/auto_exposure/metering:1)
# --pan=M (camera slides M metres right a frame; --pan-static: still at the end position, the reference)
# --bounces=N (path tracing bounces after the shot sets its own; 0: direct light only)
# --flow=property:value (a PhysXFlow3D property in the physx shot, or a PhysXParticleFluid3D one in the fluid shot)
# --sky (the physx shot under a procedural sky that is also its ambient light)
# --sun=pitch,yaw (the physx shot's sun, in degrees)
# --freeze=N (raster until N frames before the end, then time stops and the path tracer accumulates)
# --fog=D (environment fog of density D per metre over any shot, grey-blue, for the path tracer's fog paths)
# --gloss=R (the room shot's floor roughness, default 0.7: a polished floor for glossy reuse)
# --pair (with --freeze: also save the raster frame of the same frozen scene as <out>_raster.png, and with the gas's
#   surface glow off as <out>_raster_noglow.png, before the path tracer starts) --taa (raster with TAA)
# --time-glow (raster, with a gas shot such as smokelamp: after --frames, alternates the gas's surface glow off and on
#   in blocks of 60 frames for 8 blocks and prints the GPU frame time of each state, then quits)
# --metal=M (room: the floor's metallic)
# --bulbs=0 (night: the lamps' point lights without their glowing bulbs, so only the lights' own sampling shows)
# --light-recolor=N (every light turns blue at frame N, 1 = from the start: a cache's lag shows as the old colour lingering)
var shot := "lights"
var spp := 16
var out := "out.png"
var frames := 3
var far := 0
var raster := false
var rr := false
var bounces := -1
var flow_props := {}
var sky := false
var sun_rotation := Vector3.INF # --sun=pitch,yaw (degrees): the physx shot's sun
var freeze := 0
var gloss := 0.7
var fog := 0.0
var metal := 0.0 # --metal=M: the room floor's metallic (with --gloss, a polished metal floor)
var bulbs := true # --bulbs=0: the night shot's lamps without their glowing bulbs (point lights alone)
var pan := 0.0 # --pan=M: the camera slides M metres to its right every frame (disocclusions for temporal reuse)
var pan_static := false # --pan-static: the camera starts where --pan would end, still (the moving shot's reference)
var pair := false
var capturing := false
var gas: Node = null # the shot's PhysXFlow3D, for --pair's glow-off frame
var time_glow := false
var light_recolor := 0
var n := 0
var env := Environment.new()

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shot="): shot = a.substr(7)
		elif a.begins_with("--spp="): spp = int(a.substr(6))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--frames="): frames = int(a.substr(9))
		elif a.begins_with("--far="): far = int(a.substr(6))
		elif a == "--raster": raster = true
		elif a == "--rr": rr = true
		elif a.begins_with("--bounces="): bounces = int(a.substr(10))
		elif a.begins_with("--flow="):
			var fkv := a.substr(7).split(":")
			flow_props[fkv[0]] = float(fkv[1])
		elif a == "--sky": sky = true
		elif a.begins_with("--sun="):
			var sv := a.substr(6).split(",")
			sun_rotation = Vector3(float(sv[0]), float(sv[1]), 0)
		elif a.begins_with("--freeze="): freeze = int(a.substr(9))
		elif a.begins_with("--gloss="): gloss = float(a.substr(8))
		elif a.begins_with("--fog="): fog = float(a.substr(6))
		elif a.begins_with("--metal="): metal = float(a.substr(8))
		elif a.begins_with("--bulbs="): bulbs = int(a.substr(8)) != 0
		elif a.begins_with("--pan="): pan = float(a.substr(6))
		elif a == "--pan-static": pan_static = true
		elif a == "--pair": pair = true
		elif a == "--time-glow": time_glow = true
		elif a.begins_with("--light-recolor="): light_recolor = int(a.substr(16))
		elif a == "--taa": get_viewport().use_taa = true
		elif a.begins_with("--set="):
			var kv := a.substr(6).split(":")
			ProjectSettings.set_setting(kv[0], float(kv[1]))
	seed(11)
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0)
	env.pathtracing_enabled = not raster and freeze <= 0
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 3
	env.pathtracing_denoiser = 0
	if rr:
		# DLSS Ray Reconstruction: needs DLSS scaling on the viewport (RTX GPU, Windows).
		env.pathtracing_denoiser = RenderingServer.PT_DENOISER_DLSS_RAY_RECONSTRUCTION
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	call("shot_" + shot)
	if bounces >= 0:
		env.pathtracing_max_bounces = bounces
	if fog > 0.0:
		env.fog_enabled = true
		env.fog_light_color = Color(0.45, 0.5, 0.58)
		env.fog_density = fog

func mat(c: Color, r := 0.6) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = c
	m.roughness = r
	return m

func box(size: Vector3, pos: Vector3, m: Material) -> MeshInstance3D:
	var b := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = size
	bm.material = m
	b.mesh = bm
	b.position = pos
	add_child(b)
	return b

func plane(size: Vector2, m: Material) -> MeshInstance3D:
	var g := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = size
	pm.material = m
	g.mesh = pm
	add_child(g)
	return g

func camera(pos: Vector3, look: Vector3, fov := 55.0) -> void:
	var cam := Camera3D.new()
	add_child(cam)
	cam.position = pos
	cam.look_at(look)
	cam.fov = fov
	cam.far = 12000.0
	cam.current = true

func emissive(c: Color, e: float) -> StandardMaterial3D:
	var m := mat(c)
	m.emission_enabled = true
	m.emission = c
	m.emission_energy_multiplier = e
	var img := Image.create(4, 4, false, Image.FORMAT_RGB8)
	img.fill(Color.WHITE)
	m.emission_texture = ImageTexture.create_from_image(img)
	return m

# A closed room lit by the sun through one window: a bright patch on the floor, and everything else
# (walls, ceiling, the far corner, a table and a cabinet) lit only by light bounced off it.
func shot_room() -> void:
	env.tonemap_exposure = 2.0
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 110, 0)
	sun.light_energy = 3.0
	sun.shadow_enabled = true
	add_child(sun)
	var wall := mat(Color(0.75, 0.72, 0.66), 0.9)
	var floor_m := mat(Color(0.55, 0.42, 0.3), gloss)
	floor_m.metallic = metal
	var t := 0.3
	# floor, ceiling, back (-z), left (-x), right (+x) walls of an 8 x 3 x 6 m room
	box(Vector3(8 + 2 * t, t, 6 + 2 * t), Vector3(0, -t / 2, 0), floor_m)
	box(Vector3(8 + 2 * t, t, 6 + 2 * t), Vector3(0, 3 + t / 2, 0), wall)
	box(Vector3(8 + 2 * t, 3, t), Vector3(0, 1.5, -3 - t / 2), wall)
	box(Vector3(t, 3, 6), Vector3(-4 - t / 2, 1.5, 0), wall)
	# the right wall has a 1.6 x 1.4 m window, its sill 0.9 m up
	box(Vector3(t, 3, 2.2), Vector3(4 + t / 2, 1.5, -1.9), wall)
	box(Vector3(t, 3, 2.2), Vector3(4 + t / 2, 1.5, 1.9), wall)
	box(Vector3(t, 0.9, 1.6), Vector3(4 + t / 2, 0.45, 0), wall)
	box(Vector3(t, 0.7, 1.6), Vector3(4 + t / 2, 2.65, 0), wall)
	# front wall (+z) behind the camera, with the camera inside the room
	box(Vector3(8 + 2 * t, 3, t), Vector3(0, 1.5, 3 + t / 2), wall)
	var wood := mat(Color(0.35, 0.22, 0.14), 0.6)
	box(Vector3(1.6, 0.06, 0.9), Vector3(-1.5, 0.75, -1.2), wood)
	for x in [-2.2, -0.8]:
		for z in [-1.55, -0.85]:
			box(Vector3(0.06, 0.72, 0.06), Vector3(x, 0.36, z), wood)
	box(Vector3(1.2, 1.8, 0.5), Vector3(-3.3, 0.9, -2.5), mat(Color(0.3, 0.4, 0.5), 0.8))
	box(Vector3(0.5, 0.5, 0.5), Vector3(1.5, 0.25, 1.0), mat(Color(0.7, 0.2, 0.15), 0.5))
	camera(Vector3(2.6, 1.6, 2.7), Vector3(-2.0, 0.9, -2.0), 70)

# A long night street: two rows of lamp posts, 4 m apart for 600 m (300 lamps), plus --far lamps over 10 km.
func shot_lights() -> void:
	env.tonemap_exposure = 1.6
	plane(Vector2(40, 2600), mat(Color(0.35, 0.35, 0.36), 0.35)).position = Vector3(0, 0, -600)
	var bulb := emissive(Color(1.0, 0.8, 0.55), 8.0)
	var pole := mat(Color(0.2, 0.2, 0.2), 0.5)
	for side in [-1, 1]:
		box(Vector3(2, 6, 2500), Vector3(side * 16, 3, -1200), mat(Color(0.45, 0.43, 0.4)))
		for i in 150:
			var z := 10.0 - i * 8.0 - (4.0 if side > 0 else 0.0)
			var x: float = side * 6.0
			box(Vector3(0.12, 4.0, 0.12), Vector3(x, 2.0, z), pole)
			box(Vector3(0.3, 0.12, 0.3), Vector3(x, 4.06, z), bulb)
			var l := OmniLight3D.new()
			# Beside the pole, under the bulb: inside the pole every shadow ray would stop on it.
			l.position = Vector3(x - side * 0.2, 3.9, z)
			l.omni_range = 10.0
			l.light_energy = 3.0
			l.light_color = Color(1.0, 0.78, 0.5)
			l.light_size = 0.1
			l.shadow_enabled = true
			add_child(l)
	for i in far:
		var fl := OmniLight3D.new()
		fl.position = Vector3(randf_range(-5000, 5000), 3.0, randf_range(-5000, 5000))
		fl.omni_range = 9.0
		fl.light_energy = 2.0
		add_child(fl)
	camera(Vector3(0, 4.0, 18), Vector3(0, 2.0, -200), 50)

# A square under festoon lights: 400 bulbs on strings 4 m up, each reaching 30 m, so every point
# sees a hundred or more lights at once, with columns and kiosks casting shadows among them.
func shot_plaza() -> void:
	env.tonemap_exposure = 1.2
	plane(Vector2(120, 120), mat(Color(0.4, 0.38, 0.36), 0.5))
	var stone := mat(Color(0.55, 0.52, 0.48), 0.8)
	for i in 6:
		for j in 6:
			if (i + j) % 2 == 0:
				box(Vector3(0.8, 5.0, 0.8), Vector3((i - 2.5) * 7.0, 2.5, (j - 2.5) * 7.0), stone)
			elif i % 3 == 1:
				box(Vector3(2.5, 2.2, 1.6), Vector3((i - 2.5) * 7.0, 1.1, (j - 2.5) * 7.0), stone)
	for k in 400:
		var row := k / 20
		var col := k % 20
		var p := Vector3((col - 9.5) * 2.2, 4.2 - 0.4 * sin(PI * (col + 0.5) / 20.0), (row - 9.5) * 2.2)
		var l := OmniLight3D.new()
		l.position = p
		l.omni_range = 30.0
		l.light_energy = 0.25
		l.light_color = Color.from_hsv(randf(), 0.5, 1.0)
		l.light_size = 0.05
		l.shadow_enabled = true
		add_child(l)
	camera(Vector3(0, 1.8, 26), Vector3(0, 1.5, 0), 60)

# Daylight under a leafy pergola: a procedural sky as the ambient light, the sun through gaps in a canopy of leaf
# tiles (some back-lit, as leaves are), a glass pane and posts. Most of the ground under it sees the sky only through
# the gaps, the case where the sky's light is noisiest at low samples per pixel (rendering/pathtracing/sky_light_sampling).
func shot_canopy() -> void:
	env.tonemap_exposure = 1.0
	var s := Sky.new()
	s.sky_material = ProceduralSkyMaterial.new()
	env.sky = s
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55, 140, 0)
	sun.light_energy = 1.0
	sun.shadow_enabled = true
	add_child(sun)
	plane(Vector2(80, 80), mat(Color(0.42, 0.4, 0.33), 0.85))
	var wood := mat(Color(0.45, 0.33, 0.22), 0.7)
	var leaf := mat(Color(0.18, 0.32, 0.1), 0.6)
	var leaf_lit := mat(Color(0.2, 0.36, 0.1), 0.55)
	leaf_lit.backlight_enabled = true
	leaf_lit.backlight = Color(0.25, 0.4, 0.08)
	for i in 4:
		for j in 3:
			box(Vector3(0.18, 3.0, 0.18), Vector3((i - 1.5) * 3.0, 1.5, (j - 1.0) * 3.0), wood)
	for i in 12:
		box(Vector3(10.0, 0.12, 0.1), Vector3(0, 3.05, (i - 5.5) * 0.6), wood)
	for i in 30:
		for j in 24:
			if randf() < 0.62:
				var t := box(Vector3(0.32, 0.02, 0.3), Vector3((i - 14.5) * 0.33 + randf_range(-0.08, 0.08), 3.2 + randf() * 0.25, (j - 11.5) * 0.3), leaf_lit if randf() < 0.5 else leaf)
				t.rotation = Vector3(randf_range(-0.5, 0.5), randf() * TAU, randf_range(-0.5, 0.5))
	var glass := mat(Color(0.9, 0.95, 1.0), 0.05)
	glass.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	glass.albedo_color.a = 0.25
	box(Vector3(2.0, 1.6, 0.04), Vector3(1.5, 0.8, -1.2), glass)
	box(Vector3(1.0, 0.8, 1.0), Vector3(-1.8, 0.4, 0.6), mat(Color(0.7, 0.7, 0.68), 0.5))
	camera(Vector3(-4.2, 1.4, 5.5), Vector3(0.5, 1.2, -0.5), 65)

# Blocks of a city at night: 1024 street lamps on a 32 x 32 grid, 14 m apart, seen from above.
func shot_city() -> void:
	env.tonemap_exposure = 1.6
	plane(Vector2(600, 600), mat(Color(0.35, 0.35, 0.36), 0.4))
	var bulb := emissive(Color(1.0, 0.8, 0.55), 8.0)
	var bm := mat(Color(0.5, 0.48, 0.45), 0.8)
	for bx in 16:
		for bz in 16:
			var h := randf_range(3.0, 14.0)
			box(Vector3(20, h, 20), Vector3((bx - 7.5) * 28.0, h * 0.5, (bz - 7.5) * 28.0), bm)
	for x in 32:
		for z in 32:
			var p := Vector3((x - 15.5) * 14.0, 4.0, (z - 15.5) * 14.0)
			# keep lamps in the streets between blocks
			p.x = (floor(x / 2.0) - 7.5) * 28.0 + 14.0
			p.z = (z - 15.5) * 14.0
			if z % 2 == 0:
				p = Vector3((x - 15.5) * 14.0, 4.0, (floor(z / 2.0) - 7.5) * 28.0 + 14.0)
			box(Vector3(0.4, 0.15, 0.4), p + Vector3(0, 0.1, 0), bulb)
			var l := OmniLight3D.new()
			l.position = p
			l.omni_range = 12.0
			l.light_energy = 3.0
			l.light_color = Color.from_hsv(randf_range(0.05, 0.12), randf_range(0.2, 0.6), 1.0)
			l.light_size = 0.1
			l.shadow_enabled = true
			add_child(l)
	camera(Vector3(0, 90, 170), Vector3(0, 0, -20), 55)

# A big floor with a fine checker and line grid, seen at a grazing angle.
func shot_textures() -> void:
	env.background_color = Color(0.55, 0.6, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.4, 0.45, 0.5)
	var s := 1024
	var img := Image.create(s, s, false, Image.FORMAT_RGB8)
	for y in s:
		for x in s:
			var c := 0.82 if ((x / 32) + (y / 32)) % 2 == 0 else 0.25
			if x % 128 < 3 or y % 128 < 3: c = 0.05
			if (x + y) % 64 == 0: c = 0.95
			img.set_pixel(x, y, Color(c, c * 0.95, c * 0.9))
	img.generate_mipmaps()
	var m := mat(Color.WHITE, 0.8)
	m.albedo_texture = ImageTexture.create_from_image(img)
	m.uv1_scale = Vector3(40, 40, 1)
	m.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC
	plane(Vector2(400, 400), m).position = Vector3(0, 0, -150)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.light_energy = 1.5
	add_child(sun)
	camera(Vector3(0, 2.0, 40), Vector3(0, 0, -60), 60)

# A clear glass pane in sunlight over a white floor.
func shot_glass() -> void:
	env.background_color = Color(0.5, 0.55, 0.65)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.3, 0.32, 0.35)
	plane(Vector2(30, 30), mat(Color(0.85, 0.85, 0.85), 0.7))
	var g := mat(Color(0.75, 0.9, 0.85, 0.25), 0.05)
	g.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	box(Vector3(4, 3, 0.05), Vector3(0, 1.6, 0), g)
	var frame := mat(Color(0.15, 0.15, 0.15), 0.5)
	box(Vector3(4.2, 0.1, 0.1), Vector3(0, 3.15, 0), frame)
	box(Vector3(4.2, 0.1, 0.1), Vector3(0, 0.05, 0), frame)
	box(Vector3(0.1, 3.2, 0.1), Vector3(-2.05, 1.6, 0), frame)
	box(Vector3(0.1, 3.2, 0.1), Vector3(2.05, 1.6, 0), frame)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 20, 0)
	sun.light_energy = 2.0
	sun.shadow_enabled = true
	add_child(sun)
	camera(Vector3(5, 4.5, -8), Vector3(0, 0.5, 2), 55)

# PhysX module: a flag in gusty wind, a Blast wall a ball breaks, a crate stack, a smoke plume.
# Needs a build with the PhysX module; record a clip with --write-movie and --frames=N.
func shot_physx() -> void:
	# One wind for the scene: the flag and the smoke both get it.
	var wind := Vector3(4.5, 0.2, 1.0)
	if not ClassDB.class_exists("PhysXCloth3D"):
		push_error("This build has no PhysX module.")
		get_tree().quit(1)
		return
	env.background_color = Color(0.05, 0.06, 0.08)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.12, 0.12, 0.14)
	if sky:
		var s := Sky.new()
		s.sky_material = ProceduralSkyMaterial.new()
		env.sky = s
		env.background_mode = Environment.BG_SKY
		env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	camera(Vector3(0.3, 2.3, 6.6), Vector3(0, 1.2, -0.4), 50)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 160, 0) if sun_rotation == Vector3.INF else sun_rotation
	sun.light_energy = 1.4
	sun.shadow_enabled = true
	add_child(sun)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(3.4, 1.4, 1.6)
	lamp.light_color = Color(1, 0.6, 0.3)
	lamp.light_energy = 5
	lamp.omni_range = 7
	lamp.shadow_enabled = true
	add_child(lamp)
	var floor_mesh := plane(Vector2(40, 40), mat(Color(0.5, 0.5, 0.52), 0.8))
	var ground := StaticBody3D.new()
	var gs := CollisionShape3D.new()
	gs.shape = WorldBoundaryShape3D.new()
	ground.add_child(gs)
	add_child(ground)
	floor_mesh.name = "Floor"

	# Flag on a pole: a 24 x 16 cloth grid pinned along its pole edge.
	box(Vector3(0.08, 3.2, 0.08), Vector3(-3.6, 1.6, -0.5), mat(Color(0.3, 0.3, 0.32), 0.4))
	var flag = ClassDB.instantiate("PhysXCloth3D")
	flag.grid_size = Vector2(1.8, 1.1)
	flag.grid_columns = 24
	flag.grid_rows = 16
	flag.pin_mode = 3 # left edge
	flag.wind = wind
	flag.simulation_mode = 2 # CPU solver: tear() needs it
	flag.wind_turbulence = 0.6
	flag.position = Vector3(-2.66, 2.6, -0.5)
	var flag_mat := mat(Color(0.85, 0.22, 0.16), 0.7)
	flag_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	flag.material_override = flag_mat
	add_child(flag)
	# A gust rips the flag through the middle, from the free end toward the pole (tear() cuts
	# a lengthening line over half a second), leaving two tails.
	get_tree().create_timer(3.2, true, true).timeout.connect(func() -> void:
		flag.wind = wind * 2.5
		for k in 12:
			flag.tear(Vector3(1.0, 0.0, 0.0), Vector3(1.0 - 0.13 * (k + 1), 0.0, 0.0))
			await get_tree().create_timer(0.04, true, true).timeout)

	# Blast wall: a box fractured into 40 Voronoi cells, grounded, broken by a ball.
	var wall_mesh := BoxMesh.new()
	wall_mesh.size = Vector3(2.0, 1.6, 0.25)
	var authoring = ClassDB.instantiate("PhysXBlastAuthoring")
	var asset = authoring.fracture_mesh(wall_mesh, 40, 7)
	var wall = ClassDB.instantiate("PhysXDestructible3D")
	wall.blast_asset = asset
	wall.anchor = 1 # grounded
	wall.shatter_speed = 2.5
	wall.piece_lifetime = 0.0
	wall.position = Vector3(0.2, 0.8, 0)
	wall.material_override = mat(Color(0.72, 0.68, 0.62), 0.9)
	add_child(wall)
	var ball := RigidBody3D.new()
	var bc := CollisionShape3D.new()
	var bs := SphereShape3D.new()
	bs.radius = 0.25
	bc.shape = bs
	ball.add_child(bc)
	var bm := MeshInstance3D.new()
	var sm := SphereMesh.new()
	sm.radius = 0.25
	sm.height = 0.5
	sm.material = mat(Color(0.15, 0.15, 0.17), 0.3)
	bm.mesh = sm
	ball.add_child(bm)
	ball.mass = 40.0
	ball.position = Vector3(0.2, 1.0, 6.0)
	ball.freeze = true
	add_child(ball)
	ball.contact_monitor = true
	ball.max_contacts_reported = 4
	ball.body_entered.connect(func(_b: Node) -> void:
		if not wall.is_fractured() and ball.position.z < 1.0:
			wall.apply_radial_damage(ball.position + Vector3(0, 0, -0.2), 2.5, 0.35, 0.75))
	get_tree().create_timer(1.0, true, true).timeout.connect(func() -> void:
		ball.freeze = false
		ball.linear_velocity = Vector3(0, 1.0, -14.0))

	# Crate stack the debris runs into.
	var crate_mat := mat(Color(0.55, 0.42, 0.28), 0.8)
	for i in 6:
		var c := RigidBody3D.new()
		var cs := CollisionShape3D.new()
		var cb := BoxShape3D.new()
		cb.size = Vector3(0.5, 0.5, 0.5)
		cs.shape = cb
		c.add_child(cs)
		var cm := MeshInstance3D.new()
		var cbm := BoxMesh.new()
		cbm.size = cb.size
		cbm.material = crate_mat
		cm.mesh = cbm
		c.add_child(cm)
		var level := 0 if i < 3 else (1 if i < 5 else 2)
		var slot := i - (0 if level == 0 else (3 if level == 1 else 5))
		c.position = Vector3(-0.32 + slot * 0.52 + level * 0.26, 0.25 + level * 0.5, -1.6)
		add_child(c)

	# Smoke plume beside the lamp.
	var flow = ClassDB.instantiate("PhysXFlow3D")
	flow.smoke_density = 8.0
	flow.position = Vector3(2.5, 0, 0.6)
	for k in flow_props:
		flow.set(k, flow_props[k])
	add_child(flow)
	var em = ClassDB.instantiate("PhysXFlowEmitter3D")
	em.position = Vector3(0, 0.3, 0)
	em.radius = 0.8
	em.velocity = Vector3(0, 2.0, 0)
	em.smoke = 1.0
	em.temperature = 0.3
	flow.add_child(em)
	em.flow = em.get_path_to(flow)
	# The same wind for the gas: a box emitter that only pushes air.
	var air = ClassDB.instantiate("PhysXFlowEmitter3D")
	air.shape = 1 # box
	air.size = Vector3(8, 6, 8)
	air.position = Vector3(0, 3, 0)
	air.smoke = 0.0
	air.temperature = 0.0
	air.velocity = wind
	air.couple_rate = 0.5
	flow.add_child(air)
	air.flow = air.get_path_to(flow)
	# A static wall downwind: physics bodies are solids for the gas, so the smoke piles up
	# against it and spills round its sides and over its top.
	var screen := StaticBody3D.new()
	var ss := CollisionShape3D.new()
	var sb := BoxShape3D.new()
	sb.size = Vector3(0.15, 1.1, 2.4)
	ss.shape = sb
	screen.add_child(ss)
	var scm := MeshInstance3D.new()
	var sbm := BoxMesh.new()
	sbm.size = sb.size
	sbm.material = mat(Color(0.62, 0.64, 0.68), 0.6)
	scm.mesh = sbm
	screen.add_child(scm)
	screen.position = flow.position + Vector3(1.15, 0.55, 0.25)
	screen.rotation.y = -atan2(wind.z, wind.x)
	add_child(screen)

# A small lit scene --far metres from the world origin on x and z (try 65536), for
# rendering/pathtracing/relative_origin_grid on and off.
# Water from a pipe in a plastered wall pouring into a wooden bucket on a tiled floor, under a low side
# sun, at the PhysXParticleFluid3D defaults (clear water, isosurface). The bucket's walls, the floor and the
# wall are static boxes the fluid finds by itself (mpm_auto_colliders). A fine particle size keeps the
# surface smooth. Needs the CC0 Poly Haven assets fetch_ext.sh downloads into ext/.
func ext_material(name: String, uv_scale: float, metallic := 0.0) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	var dir := "res://ext/%s/" % name
	m.albedo_texture = ImageTexture.create_from_image(Image.load_from_file(dir + "Diffuse.jpg"))
	m.normal_enabled = true
	m.normal_texture = ImageTexture.create_from_image(Image.load_from_file(dir + "nor_gl.jpg"))
	m.roughness_texture = ImageTexture.create_from_image(Image.load_from_file(dir + "Rough.jpg"))
	m.roughness_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_GREEN
	m.ao_enabled = true
	m.ao_texture = ImageTexture.create_from_image(Image.load_from_file(dir + "AO.jpg"))
	m.metallic = metallic
	m.uv1_triplanar = true
	m.uv1_world_triplanar = true
	m.uv1_scale = Vector3.ONE * uv_scale
	return m

# A pipe along +Z with a real bore: outer and inner walls and the ring at the open end.
func pipe_mesh(r_out: float, r_in: float, length: float, m: Material) -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var seg := 32
	for k in seg:
		var a0 := TAU * k / seg
		var a1 := TAU * (k + 1) / seg
		var d0 := Vector3(cos(a0), sin(a0), 0)
		var d1 := Vector3(cos(a1), sin(a1), 0)
		for wall in [[r_out, 1.0], [r_in, -1.0]]:
			var r: float = wall[0]
			var sgn: float = wall[1]
			var p00 := d0 * r
			var p01 := d1 * r
			var p10 := d0 * r + Vector3(0, 0, length)
			var p11 := d1 * r + Vector3(0, 0, length)
			var tri := [p00, p10, p11, p00, p11, p01] if sgn > 0.0 else [p00, p11, p10, p00, p01, p11]
			for v in tri:
				var vv: Vector3 = v
				st.set_normal(Vector3(vv.x, vv.y, 0).normalized() * sgn)
				st.set_uv(Vector2(vv.z, atan2(vv.y, vv.x)))
				st.add_vertex(vv)
		var z := Vector3(0, 0, length)
		for v in [d0 * r_in + z, d1 * r_out + z, d0 * r_out + z, d0 * r_in + z, d1 * r_in + z, d1 * r_out + z]:
			st.set_normal(Vector3(0, 0, 1))
			st.add_vertex(v)
	st.set_material(m)
	return st.commit()

func static_box(size: Vector3, xform: Transform3D) -> void:
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var bs := BoxShape3D.new()
	bs.size = size
	cs.shape = bs
	body.add_child(cs)
	body.transform = xform
	add_child(body)

# Cold, heavy smoke released on the flank of a valley built as a trimesh (not a box), so only the Flow
# terrain_floor keeps it out of the ground: it should slide down the slope and pool along the valley floor.
# Compare with --flow=terrain_floor:0.
func valley_h(x: float, z: float) -> float:
	return 0.45 * abs(x) + 0.12 * z

func shot_flowslope() -> void:
	if not ClassDB.class_exists("PhysXFlow3D"):
		push_error("This build has no PhysX module.")
		get_tree().quit(1)
		return
	var s := Sky.new()
	s.sky_material = ProceduralSkyMaterial.new()
	env.sky = s
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -60, 0)
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	add_child(sun)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var n := 48
	var half := 9.0
	var faces := PackedVector3Array()
	for j in n:
		for i in n:
			var x0 := -half + 2.0 * half * i / n
			var x1 := -half + 2.0 * half * (i + 1) / n
			var z0 := -half + 2.0 * half * j / n
			var z1 := -half + 2.0 * half * (j + 1) / n
			var q := [Vector3(x0, valley_h(x0, z0), z0), Vector3(x1, valley_h(x1, z0), z0), Vector3(x1, valley_h(x1, z1), z1), Vector3(x0, valley_h(x0, z1), z1)]
			for v in [q[0], q[1], q[2], q[0], q[2], q[3]]:
				st.add_vertex(v)
				faces.append(v)
	st.generate_normals()
	st.set_material(mat(Color(0.42, 0.40, 0.36), 0.9))
	var ground := MeshInstance3D.new()
	ground.mesh = st.commit()
	add_child(ground)
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var tri := ConcavePolygonShape3D.new()
	tri.set_faces(faces)
	cs.shape = tri
	body.add_child(cs)
	add_child(body)
	var flow = ClassDB.instantiate("PhysXFlow3D")
	flow.cell_size = 0.08
	flow.smoke_density = 6.0
	flow.smoke_fade = 0.15
	flow.combustion = false
	flow.smoke_buoyancy = -3.0 # heavier than air
	for k in flow_props:
		flow.set(k, flow_props[k])
	add_child(flow)
	var em = ClassDB.instantiate("PhysXFlowEmitter3D")
	em.position = Vector3(-4.0, valley_h(-4.0, -2.0) + 0.5, -2.0)
	em.radius = 0.5
	em.velocity = Vector3(1.5, -0.5, 0.0)
	em.smoke = 1.0
	em.temperature = 0.0
	flow.add_child(em)
	em.flow = em.get_path_to(flow)
	camera(Vector3(3.0, 4.2, 5.0), Vector3(-1.8, 1.0, -1.5), 50)
	if OS.get_cmdline_user_args().has("--vehicle"):
		# A car (its shapes live on its own PhysX actor, not Godot's) driving down the valley floor through
		# the pooled dust: the gas must part round it, with no errors gathering its colliders.
		var car = ClassDB.instantiate("PhysXVehicle3D")
		car.mass = 900.0
		car.max_engine_torque = 300.0
		car.can_sleep = false
		var ccs := CollisionShape3D.new()
		ccs.shape = BoxShape3D.new()
		(ccs.shape as BoxShape3D).size = Vector3(1.6, 0.6, 3.2)
		ccs.position = Vector3(0, 0.45, 0)
		car.add_child(ccs)
		var body_mesh := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(1.6, 0.6, 3.2)
		bm.material = mat(Color(0.6, 0.15, 0.1), 0.5)
		body_mesh.mesh = bm
		body_mesh.position = ccs.position
		car.add_child(body_mesh)
		for k in 4:
			var w = ClassDB.instantiate("PhysXVehicleWheel3D")
			w.position = Vector3(0.75 if k % 2 == 0 else -0.75, 0.0, 1.1 if k < 2 else -1.1)
			w.radius = 0.32
			w.half_width = 0.12
			w.use_as_steering = k < 2
			w.use_as_traction = true
			car.add_child(w)
		car.position = Vector3(0.0, valley_h(0.0, -7.5) + 0.6, -7.5)
		add_child(car)
		get_tree().create_timer(2.0, true, true).timeout.connect(func() -> void: car.throttle = 0.6)
	if OS.get_cmdline_user_args().has("--mover"):
		# A crate sliding down the flank through the dust: it must push the gas, and never become floor.
		var crate := RigidBody3D.new()
		var cc := CollisionShape3D.new()
		var cbs := BoxShape3D.new()
		cbs.size = Vector3(0.8, 0.8, 0.8)
		cc.shape = cbs
		crate.add_child(cc)
		var cm := MeshInstance3D.new()
		var cbm := BoxMesh.new()
		cbm.size = cbs.size
		cbm.material = mat(Color(0.55, 0.42, 0.28), 0.8)
		cm.mesh = cbm
		crate.add_child(cm)
		crate.physics_material_override = PhysicsMaterial.new()
		crate.physics_material_override.friction = 0.05
		crate.position = Vector3(-6.5, valley_h(-6.5, -1.6) + 0.7, -1.6)
		add_child(crate)

# A campfire on a wooded slope at dusk: Flow combustion (fuel burns above its ignition temperature into heat and
# smoke), the gas glowing by its heat, PhysXFlow3D's fire light (raster) and embers, and the smoke, heavier than
# the air once cool, settling down the slope on the terrain floor. Poly Haven CC0 assets (fetch_ext.sh).
func campfire_h(x: float, z: float) -> float:
	return 0.14 * z + 0.03 * sin(1.7 * x) * cos(1.3 * z)

func gltf_scene(path: String) -> Node3D:
	var doc := GLTFDocument.new()
	var gstate := GLTFState.new()
	doc.append_from_file(path, gstate)
	return doc.generate_scene(gstate)

func shot_campfire() -> void:
	if not ClassDB.class_exists("PhysXFlow3D"):
		push_error("This build has no PhysX module.")
		get_tree().quit(1)
		return
	if not FileAccess.file_exists("res://ext/rocks/rock_moss_set_01_1k.gltf"):
		push_error("Run fetch_ext.sh first: the campfire shot uses CC0 Poly Haven assets.")
		get_tree().quit(1)
		return
	# Dusk: a low, cool sky; the fire is the warm light.
	var s := Sky.new()
	var sm := ProceduralSkyMaterial.new()
	sm.sky_top_color = Color(0.10, 0.14, 0.26)
	sm.sky_horizon_color = Color(0.36, 0.30, 0.34)
	sm.ground_horizon_color = Color(0.20, 0.18, 0.18)
	sm.ground_bottom_color = Color(0.05, 0.05, 0.05)
	sm.sky_energy_multiplier = 0.35
	s.sky_material = sm
	env.sky = s
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 0.6
	# Dusk haze: the far ground fades into the sky.
	env.fog_enabled = true
	env.fog_light_color = Color(0.12, 0.1, 0.12)
	env.fog_density = 0.03
	env.fog_sky_affect = 0.0
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-8, 120, 0) if sun_rotation == Vector3.INF else sun_rotation
	sun.light_color = Color(0.75, 0.62, 0.65)
	sun.light_energy = 0.25
	sun.shadow_enabled = true
	add_child(sun)
	# Looking down at the fire, so the frame ends on firelit and dark ground, not at a horizon.
	camera(Vector3(1.7, campfire_h(1.7, 2.2) + 1.6, 2.2), Vector3(0.0, 0.12, -0.15), 30)

	# Ground: forest floor, burned black in a ring round the fire (one shader, so raster and PT agree).
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var n := 120
	var half := 30.0
	var faces := PackedVector3Array()
	for j in n:
		for i in n:
			var x0 := -half + 2.0 * half * i / n
			var x1 := -half + 2.0 * half * (i + 1) / n
			var z0 := -half + 2.0 * half * j / n
			var z1 := -half + 2.0 * half * (j + 1) / n
			var q := [Vector3(x0, campfire_h(x0, z0), z0), Vector3(x1, campfire_h(x1, z0), z0), Vector3(x1, campfire_h(x1, z1), z1), Vector3(x0, campfire_h(x0, z1), z1)]
			for v in [q[0], q[1], q[2], q[0], q[2], q[3]]:
				st.set_uv(Vector2(v.x, v.z))
				st.add_vertex(v)
				faces.append(v)
	st.generate_normals()
	st.generate_tangents()
	var gsh := Shader.new()
	gsh.code = """shader_type spatial;
uniform sampler2D forest_albedo : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D forest_normal : hint_normal, filter_linear_mipmap, repeat_enable;
uniform sampler2D forest_rough : filter_linear_mipmap, repeat_enable;
uniform sampler2D burn_albedo : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D burn_normal : hint_normal, filter_linear_mipmap, repeat_enable;
uniform sampler2D burn_rough : filter_linear_mipmap, repeat_enable;
uniform vec2 fire = vec2(0.0);
void fragment() {
	vec2 uv = UV * 0.5;
	float r = length(UV - fire);
	float edge = texture(burn_rough, UV * 0.37).g;
	float b = 1.0 - smoothstep(0.7, 1.4, r + 0.3 * (edge - 0.5));
	ALBEDO = mix(texture(forest_albedo, uv).rgb, texture(burn_albedo, uv * 1.5).rgb, b);
	NORMAL_MAP = mix(texture(forest_normal, uv).rgb, texture(burn_normal, uv * 1.5).rgb, b);
	ROUGHNESS = mix(texture(forest_rough, uv).g, texture(burn_rough, uv * 1.5).g, b);
}
"""
	var gm := ShaderMaterial.new()
	gm.shader = gsh
	for pair in [["forest", "forest_ground_04"], ["burn", "burned_ground_01"]]:
		var dir := "res://ext/%s/" % pair[1]
		gm.set_shader_parameter(pair[0] + "_albedo", ImageTexture.create_from_image(Image.load_from_file(dir + "Diffuse.jpg")))
		gm.set_shader_parameter(pair[0] + "_normal", ImageTexture.create_from_image(Image.load_from_file(dir + "nor_gl.jpg")))
		gm.set_shader_parameter(pair[0] + "_rough", ImageTexture.create_from_image(Image.load_from_file(dir + "Rough.jpg")))
	st.set_material(gm)
	var ground := MeshInstance3D.new()
	ground.mesh = st.commit()
	add_child(ground)
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var tri := ConcavePolygonShape3D.new()
	tri.set_faces(faces)
	cs.shape = tri
	body.add_child(cs)
	add_child(body)

	# A ring of mossy stones (the rock set's six rocks, scaled to 25-35 cm, twice round) and dry branches leaned
	# into a cone over the fire.
	var rocks := gltf_scene("res://ext/rocks/rock_moss_set_01_1k.gltf")
	var rock_meshes := []
	for c in rocks.find_children("*", "MeshInstance3D", true, false):
		rock_meshes.append(c)
	var ring := 11
	for k in ring:
		var src: MeshInstance3D = rock_meshes[k % rock_meshes.size()]
		var r := MeshInstance3D.new()
		r.mesh = src.mesh
		var a := TAU * k / ring
		var p := Vector3(cos(a) * 0.5, 0, sin(a) * 0.5)
		p.y = campfire_h(p.x, p.z) + 0.02
		var sc := 0.11 + 0.025 * sin(3.7 * k)
		r.transform = Transform3D(Basis(Vector3.UP, a * 1.7 + k).scaled(Vector3(sc, sc * 0.8, sc)), p)
		add_child(r)
	rocks.free()
	var sticks := gltf_scene("res://ext/branches/dry_branches_medium_01_1k.gltf")
	var stick_meshes := []
	for c in sticks.find_children("*", "MeshInstance3D", true, false):
		stick_meshes.append(c)
	var base_y := campfire_h(0, 0)
	# The burning ends char and glow: the wood's own textures, blackened towards the fuel bed, with glowing cracks
	# (Voronoi cell edges, the alligator pattern of charred wood) whose glow is the blackbody colour of the heat.
	var char_sh := Shader.new()
	char_sh.code = """shader_type spatial;
uniform sampler2D albedo_tex : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D normal_tex : hint_normal, filter_linear_mipmap, repeat_enable;
uniform sampler2D rough_tex : filter_linear_mipmap, repeat_enable;
uniform vec3 fire = vec3(0.0);
varying vec3 wpos;
vec3 hash3(vec3 p) {
	p = vec3(dot(p, vec3(127.1, 311.7, 74.7)), dot(p, vec3(269.5, 183.3, 246.1)), dot(p, vec3(113.5, 271.9, 124.6)));
	return fract(sin(p) * 43758.5453);
}
// Distance to the nearest Voronoi cell edge (F2 - F1).
float cell_edge(vec3 p) {
	vec3 i = floor(p);
	float f1 = 8.0, f2 = 8.0;
	for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
		vec3 c = vec3(float(x), float(y), float(z));
		float d = length(i + c + hash3(i + c) - p);
		if (d < f1) { f2 = f1; f1 = d; } else if (d < f2) { f2 = d; }
	}
	return f2 - f1;
}
void vertex() {
	wpos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}
void fragment() {
	vec3 d = wpos - fire;
	float heat = (1.0 - smoothstep(0.04, 0.24, length(d.xz))) * (1.0 - smoothstep(0.02, 0.32, d.y));
	float charred = smoothstep(0.0, 0.35, heat + 0.15 * (hash3(floor(wpos * 60.0)).x - 0.5));
	vec3 wood = texture(albedo_tex, UV).rgb;
	ALBEDO = mix(wood, vec3(0.025, 0.022, 0.02), charred);
	NORMAL_MAP = texture(normal_tex, UV).rgb;
	ROUGHNESS = mix(texture(rough_tex, UV).g, 0.9, charred);
	float crack = 1.0 - smoothstep(0.02, 0.09, cell_edge(wpos * 55.0));
	float glow = crack * smoothstep(0.35, 0.9, heat);
	EMISSION = vec3(1.0, 0.33, 0.04) * glow * 6.0;
}
"""
	for k in 7:
		var src: MeshInstance3D = stick_meshes[k % stick_meshes.size()]
		var m := MeshInstance3D.new()
		m.mesh = src.mesh
		var std := src.mesh.surface_get_material(0) as StandardMaterial3D
		if std == null:
			std = src.get_active_material(0) as StandardMaterial3D
		if std:
			var cm := ShaderMaterial.new()
			cm.shader = char_sh
			cm.set_shader_parameter("albedo_tex", std.albedo_texture)
			cm.set_shader_parameter("normal_tex", std.normal_texture)
			cm.set_shader_parameter("rough_tex", std.roughness_texture)
			cm.set_shader_parameter("fire", Vector3(0, base_y, 0))
			m.material_override = cm
		var a := TAU * k / 7 + 0.3
		# Leaned into a cone: foot on the ground, tip over the fire's centre.
		var foot := Vector3(cos(a) * 0.3, base_y, sin(a) * 0.3)
		var tip := Vector3(0.02 * cos(3.0 * a), base_y + 0.36, 0.02 * sin(3.0 * a))
		var z := (tip - foot).normalized()
		var x := z.cross(Vector3.UP).normalized()
		var bz := Basis(x, z.cross(x), z)
		m.transform = Transform3D(bz.scaled(Vector3.ONE * 0.45), (foot + tip) * 0.5)
		add_child(m)
	sticks.free()

	var flow = ClassDB.instantiate("PhysXFlow3D")
	flow.cell_size = 0.015
	flow.smoke_density = 0.7
	flow.combustion = true
	# Flames about 0.7 m tall, as Heskestad's flame-height correlation gives for a ~50 kW campfire 0.4 m across:
	# the gas cools out of its glow in about a third of a second of rise.
	flow.cooling_rate = 7.0
	flow.vorticity = 4.0
	flow.buoyancy = 4.0 # hot gas rises fast and stretches into tongues
	flow.emission_strength = 8.0 # a campfire's flame against dusk exposure
	flow.temperature_range = 1.0 # the fuel bed's gas at the ramp's top, a sooty flame's ~1,500 K core
	flow.smoke_buoyancy = -0.4 # cooled smoke is heavier than the dusk air and drifts down the slope
	for k in flow_props:
		flow.set(k, flow_props[k])
	add_child(flow)
	var em = ClassDB.instantiate("PhysXFlowEmitter3D")
	em.position = Vector3(0, base_y + 0.05, 0)
	em.shape = 1 # box: a bed of burning wood
	em.size = Vector3(0.32, 0.06, 0.32)
	em.fuel = 1.0
	em.temperature = 1.0
	em.burn = 0.0
	em.smoke = 0.02
	em.divergence = 0.3
	em.velocity = Vector3(0, 1.0, 0)
	flow.add_child(em)
	em.flow = em.get_path_to(flow)

func shot_fluid() -> void:
	if not ClassDB.class_exists("PhysXParticleFluid3D"):
		push_error("This build has no PhysX module.")
		get_tree().quit(1)
		return
	if not FileAccess.file_exists("res://ext/bucket/wooden_bucket_01_1k.gltf"):
		push_error("Run fetch_ext.sh first: the fluid shot uses CC0 Poly Haven assets.")
		get_tree().quit(1)
		return
	var s := Sky.new()
	s.sky_material = ProceduralSkyMaterial.new()
	env.sky = s
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ssr_enabled = true
	camera(Vector3(0.75, 1.0, 0.8), Vector3(0.0, 0.4, -0.22), 44)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-28, -65, 0) if sun_rotation == Vector3.INF else sun_rotation
	sun.light_energy = 1.8
	sun.shadow_enabled = true
	add_child(sun)
	# Floor and wall.
	box(Vector3(20, 0.2, 20), Vector3(0, -0.1, 0), ext_material("large_grey_tiles", 0.5))
	static_box(Vector3(20, 0.2, 20), Transform3D(Basis(), Vector3(0, -0.1, 0)))
	box(Vector3(20, 4, 0.2), Vector3(0, 2.0, -0.7), ext_material("plastered_stone_wall", 0.5))
	static_box(Vector3(20, 4, 0.2), Transform3D(Basis(), Vector3(0, 2.0, -0.7)))
	# The pipe out of the wall: a flange on the wall and an open bore at its end.
	var metal := ext_material("metal_plate", 4.0, 0.85)
	var pipe := MeshInstance3D.new()
	pipe.mesh = pipe_mesh(0.026, 0.02, 0.32, metal)
	pipe.position = Vector3(0, 0.78, -0.6)
	add_child(pipe)
	var flange := MeshInstance3D.new()
	var fm := CylinderMesh.new()
	fm.top_radius = 0.06
	fm.bottom_radius = 0.06
	fm.height = 0.02
	fm.material = metal
	flange.mesh = fm
	flange.rotation_degrees = Vector3(90, 0, 0)
	flange.position = Vector3(0, 0.78, -0.59)
	add_child(flange)
	# The bucket: Poly Haven's wooden_bucket_01, its walls held by a ring of boxes and a bottom.
	var doc := GLTFDocument.new()
	var gstate := GLTFState.new()
	doc.append_from_file("res://ext/bucket/wooden_bucket_01_1k.gltf", gstate)
	var bucket: Node3D = doc.generate_scene(gstate)
	var bucket_pos := Vector3(0, 0, -0.16)
	bucket.position = bucket_pos
	bucket.rotation_degrees = Vector3(0, 40, 0)
	add_child(bucket)
	# The staves lean out: about 13 cm inside at the bottom, 16 cm at the rim.
	var ring := 16
	var lean := atan2(0.03, 0.33)
	for k in ring:
		var a := TAU * k / ring
		var r := 0.145 + 0.0175
		var basis := Basis(Vector3.UP, a) * Basis(Vector3(0, 0, 1), -lean)
		static_box(Vector3(0.035, 0.36, 2.0 * r * tan(PI / ring) + 0.02), Transform3D(basis, bucket_pos + Vector3(cos(a) * r, 0.17, -sin(a) * r)))
	static_box(Vector3(0.3, 0.04, 0.3), Transform3D(Basis(), bucket_pos + Vector3(0, 0.02, 0)))
	var fluid = ClassDB.instantiate("PhysXParticleFluid3D")
	fluid.position = Vector3(0, 0.78, -0.27)
	fluid.particle_size = 0.007
	fluid.particle_count = 120000
	fluid.mpm_domain_size = Vector3(1.2, 1.6, 1.2)
	fluid.spawn_on_ready = false
	fluid.emitting = true
	fluid.emission_radius = 0.016
	fluid.emission_velocity = Vector3(0.0, 0.0, 0.5)
	fluid.emission_rate = 8000.0
	for k in flow_props:
		fluid.set(k, flow_props[k])
	if OS.get_cmdline_user_args().has("--fluid-opaque"):
		fluid.material_override = mat(Color(0.9, 0.9, 0.9), 0.5)
	add_child(fluid)

# Steam rising out of a courtyard in the shade of its walls, an evening sun low over the left wall: the plume's top climbs
# into the sun and lights the shaded walls and floor below it, while its shaded body hides part of their sky
# (PhysXFlow3D surface_glow). Walls all round but the camera's side leave the courtyard little sky, so the gas's light
# counts for more there, as in a street canyon. Needs the CC0 Poly Haven assets fetch_ext.sh downloads into ext/.
func shot_smokewall() -> void:
	if not ClassDB.class_exists("PhysXFlow3D"):
		push_error("This build has no PhysX module.")
		get_tree().quit(1)
		return
	if not FileAccess.file_exists("res://ext/plastered_stone_wall/Diffuse.jpg"):
		push_error("Run fetch_ext.sh first: the smokewall shot uses CC0 Poly Haven assets.")
		get_tree().quit(1)
		return
	var s := Sky.new()
	s.sky_material = ProceduralSkyMaterial.new()
	env.sky = s
	env.background_mode = Environment.BG_SKY
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-15, -80, 0) if sun_rotation == Vector3.INF else sun_rotation
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 80.0
	add_child(sun)
	var tiles := plane(Vector2(60, 60), ext_material("large_grey_tiles", 0.5))
	tiles.name = "Floor"
	var plaster := ext_material("plastered_stone_wall", 0.4)
	plaster.albedo_color = Color(3.0, 3.0, 3.0) # the scan's limewash reads near black (albedo ~0.05); whitewashed
	box(Vector3(10.8, 6.0, 0.4), Vector3(0, 3.0, -4.2), plaster) # back
	box(Vector3(0.4, 6.0, 8.0), Vector3(-5.2, 3.0, -0.4), plaster) # left
	box(Vector3(0.4, 6.0, 8.0), Vector3(5.2, 3.0, -0.4), plaster) # right
	camera(Vector3(1.6, 3.0, 13.0), Vector3(0.0, 5.0, -2.0), 58)
	gas = ClassDB.instantiate("PhysXFlow3D")
	gas.cell_size = 0.15
	gas.max_blocks = 2048
	gas.combustion = false
	gas.buoyancy = 0.0
	gas.smoke_buoyancy = 2.0
	gas.smoke_fade = 0.0
	gas.vorticity = 3.0
	gas.scattering_strength = 1.0
	gas.smoke_color = Color(0.93, 0.94, 0.96)
	gas.set("ground_albedo", 0.35)
	for k in flow_props:
		gas.set(k, flow_props[k])
	add_child(gas)
	var em = ClassDB.instantiate("PhysXFlowEmitter3D")
	em.shape = 1 # box
	em.size = Vector3(1.6, 0.5, 1.6)
	em.position = Vector3(-0.5, 0.25, -1.6)
	em.smoke = 1.2
	em.temperature = 0.0
	em.fuel = 0.0
	em.velocity = Vector3(0.0, 5.0, 0.3)
	em.couple_rate = 8.0
	gas.add_child(em)

# Night in the same courtyard: smoke drifting round a wall lamp that shines out and down, away from its wall, under a
# faint moon. The wall behind the lamp and the side walls get no direct light from it; they are lit by the light the
# smoke in its beam scatters back onto them (PhysXFlow3D surface_glow), as under path tracing.
func shot_smokelamp() -> void:
	shot_smokewall()
	if gas == null:
		return
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.01, 0.012, 0.02)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.02, 0.025, 0.04)
	env.sky = null
	for c in get_children():
		if c is DirectionalLight3D:
			# Moonlight (the gas's glow grid rides on the first shadow-casting directional light's data).
			c.rotation_degrees = Vector3(-50, -30, 0) if sun_rotation == Vector3.INF else sun_rotation
			c.light_energy = 0.04
			c.light_color = Color(0.7, 0.8, 1.0)
		elif c is Camera3D:
			c.position = Vector3(2.0, 2.2, 10.5)
			c.look_at(Vector3(-0.5, 2.6, -3.0))
	var lamp := SpotLight3D.new()
	lamp.position = Vector3(-1.0, 3.6, -3.55)
	lamp.rotation_degrees = Vector3(-50, 180, 0) # out of the back wall and down
	lamp.light_color = Color(1.0, 0.78, 0.5)
	lamp.light_energy = 40.0
	lamp.spot_range = 14.0
	lamp.spot_angle = 30.0
	lamp.shadow_enabled = true
	add_child(lamp)
	box(Vector3(0.3, 0.15, 0.4), Vector3(-1.0, 3.72, -3.8), mat(Color(0.12, 0.12, 0.13), 0.5)) # its housing
	gas.smoke_buoyancy = 0.25
	gas.smoke_color = Color(0.8, 0.8, 0.82)
	for k in flow_props:
		gas.set(k, flow_props[k])
	for e in gas.get_children():
		e.size = Vector3(3.0, 0.5, 2.0)
		e.position = Vector3(-1.0, 0.25, -1.5)
		e.velocity = Vector3(0.0, 2.5, 0.4)
		e.smoke = 0.8

func shot_far() -> void:
	env.background_color = Color(0.25, 0.3, 0.4)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.pathtracing_max_bounces = 2
	plane(Vector2(40, 40), mat(Color(0.6, 0.6, 0.6), 0.9))
	var red := mat(Color(0.7, 0.15, 0.1), 0.5)
	box(Vector3(1, 1, 1), Vector3(-1, 0.5, 0), red)
	box(Vector3(2, 0.02, 0.5), Vector3(1, 0.01, 1), red)
	var shiny := mat(Color(0.8, 0.8, 0.8), 0.1)
	shiny.metallic = 1.0
	var s := MeshInstance3D.new()
	var sm := SphereMesh.new()
	sm.radius = 0.5
	sm.height = 1.0
	sm.material = shiny
	s.mesh = sm
	s.position = Vector3(1, 0.5, -1)
	add_child(s)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 40, 0)
	sun.light_energy = 1.5
	sun.shadow_enabled = true
	add_child(sun)
	var o := OmniLight3D.new()
	o.position = Vector3(0, 0.4, 1.5)
	o.omni_range = 6
	o.light_energy = 2.0
	o.light_color = Color(1, 0.7, 0.4)
	o.shadow_enabled = true
	add_child(o)
	camera(Vector3(0, 2.5, 5), Vector3(0, 0.3, 0), 50)
	position = Vector3(far, 0, far)

# A night street with bright lamp bulbs in view, under auto exposure.
func shot_night() -> void:
	env.pathtracing_max_bounces = 2
	var ca := CameraAttributesPractical.new()
	ca.auto_exposure_enabled = true
	ca.auto_exposure_speed = 50.0
	ca.auto_exposure_scale = 0.4
	get_child(0).camera_attributes = ca
	plane(Vector2(200, 200), mat(Color(0.4, 0.4, 0.4), 0.8))
	var wall := mat(Color(0.55, 0.5, 0.45), 0.9)
	for i in 6:
		for side in [-1, 1]:
			var h := 8.0 + (i * 3 % 5)
			box(Vector3(6, h, 7), Vector3(side * 9.0, h / 2, -6.0 - i * 9.0), wall)
	var bulb := emissive(Color(1.0, 0.85, 0.6), 60.0)
	bulb.albedo_color = Color.BLACK
	var pole := mat(Color(0.15, 0.15, 0.15))
	for i in 4:
		for side in [-1, 1]:
			var z := -4.0 - i * 12.0
			var p := MeshInstance3D.new()
			var cm := CylinderMesh.new()
			cm.top_radius = 0.08
			cm.bottom_radius = 0.1
			cm.height = 4.5
			cm.material = pole
			p.mesh = cm
			p.position = Vector3(side * 5.0, 2.25, z)
			add_child(p)
			var s := MeshInstance3D.new()
			var sm := SphereMesh.new()
			sm.radius = 0.25
			sm.height = 0.5
			sm.material = bulb
			s.mesh = sm
			s.position = Vector3(side * 5.0, 4.6, z)
			s.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			if bulbs:
				add_child(s)
			var l := OmniLight3D.new()
			# In the bulb (which casts no shadow): at 4.3 it sat inside the pole, which blocked every shadow ray.
			l.position = Vector3(side * 5.0, 4.6, z)
			l.light_color = Color(1.0, 0.85, 0.6)
			l.light_energy = 1.5
			l.omni_range = 14.0
			l.shadow_enabled = true
			add_child(l)
	camera(Vector3(0, 1.7, 6), Vector3(0, 2.5, -30), 60)

func _save_raster(suffix: String) -> void:
	for k in 24: # TAA settles on the frozen scene
		await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(out.get_basename() + suffix + ".png")

func _process(_d: float) -> void:
	if capturing:
		return
	n += 1
	if pan != 0.0:
		var cam := get_viewport().get_camera_3d()
		if pan_static:
			if n == 1:
				cam.position += cam.global_transform.basis.x * pan * float(frames - 1)
		elif n < frames:
			cam.position += cam.global_transform.basis.x * pan
	if light_recolor > 0 and n == light_recolor:
		for l in find_children("*", "Light3D", true, false):
			(l as Light3D).light_color = Color(0.3, 0.5, 1.0)
	if freeze > 0 and n == frames - freeze:
		Engine.time_scale = 0.0
		if pair:
			# The raster frames of the frozen scene the path tracer then traces (Flow is not the same run to run).
			capturing = true
			if gas != null:
				gas.process_mode = Node.PROCESS_MODE_DISABLED
				gas.set("surface_glow", false)
				await _save_raster("_raster_noglow")
				gas.set("surface_glow", true)
			await _save_raster("_raster")
			capturing = false
		env.pathtracing_enabled = true
	if n == frames and time_glow and gas != null:
		capturing = true
		await _time_glow()
		get_tree().quit()
		return
	if n == frames:
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(out)
		get_tree().quit()


# --time-glow: the GPU frame time with the gas's surface glow off and on, in alternating blocks (the first frames of
# each block dropped while the change settles).
func _time_glow() -> void:
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	var sums := { false: 0.0, true: 0.0 }
	var counts := { false: 0, true: 0 }
	for block in 8:
		var on := block % 2 == 1
		gas.set("surface_glow", on)
		for k in 60:
			await RenderingServer.frame_post_draw
			if k >= 10:
				sums[on] += RenderingServer.viewport_get_measured_render_time_gpu(vp)
				counts[on] += 1
	var off_ms: float = sums[false] / maxi(counts[false], 1)
	var on_ms: float = sums[true] / maxi(counts[true], 1)
	print("[time-glow] %dx%d gpu ms: glow off %.3f, on %.3f, cost %.3f" % [get_viewport().get_visible_rect().size.x, get_viewport().get_visible_rect().size.y, off_ms, on_ms, on_ms - off_ms])


# Strain tearing (PhysXCloth3D.tear_factor): nothing is cut by script. A striped ribbon tied between
# two posts and a checked flag on a pole take a wind that rises to a gale; each tears where it is
# stretched past its tear factor, the ribbon off a post, the flag from its pole edge.
func shot_tearing() -> void:
	if not ClassDB.class_exists("PhysXCloth3D"):
		push_error("This build has no PhysX module.")
		get_tree().quit(1)
		return
	env.background_color = Color(0.05, 0.06, 0.08)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.25, 0.25, 0.28)
	camera(Vector3(0.4, 3.1, 5.0), Vector3(0.0, 0.9, -0.2), 52)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 160, 0)
	sun.light_energy = 2.2
	sun.shadow_enabled = true
	add_child(sun)
	plane(Vector2(40, 40), mat(Color(0.5, 0.5, 0.52), 0.8))
	var ground := StaticBody3D.new()
	var gs := CollisionShape3D.new()
	gs.shape = WorldBoundaryShape3D.new()
	ground.add_child(gs)
	add_child(ground)
	var post_mat := mat(Color(0.3, 0.3, 0.32), 0.4)

	# One wind for both, across the ribbon's line and along the flag's.
	var wind_dir := Vector3(1.0, 0.0, -1.0).normalized()
	# Ribbon: 4 m of 8 cm wide film, 3 vertices across and 15 cm rows, tied at both ends, its line square
	# to the wind.
	var line := Vector3(1.0, 0.0, 1.0).normalized()
	var mid := Vector3(0.4, 0.0, 0.4)
	box(Vector3(0.06, 1.1, 0.06), mid - line * 2.0 + Vector3(0, 0.55, 0), post_mat)
	box(Vector3(0.06, 1.1, 0.06), mid + line * 2.0 + Vector3(0, 0.55, 0), post_mat)
	var stripes := Image.create(64, 8, false, Image.FORMAT_RGB8)
	for x in 64:
		for y in 8:
			stripes.set_pixel(x, y, Color(0.95, 0.78, 0.1) if ((x + y) / 8) % 2 == 0 else Color(0.08, 0.08, 0.08))
	var rib_mat := mat(Color(1, 1, 1), 0.5)
	rib_mat.albedo_texture = ImageTexture.create_from_image(stripes)
	rib_mat.uv1_scale = Vector3(12, 1, 1)
	rib_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	# its rest shape hangs 12 cm slack between the ties (a taut line under its own weight would need
	# infinite tension), drawn in its local XY plane: +Y along it, +X up across its width
	var verts := PackedVector3Array()
	var uvs := PackedVector2Array()
	var idx := PackedInt32Array()
	var rows := 28
	for r in rows:
		var t := float(r) / (rows - 1)
		for j in 3:
			verts.append(Vector3(-0.12 * 4.0 * t * (1.0 - t) + 0.08 * (j / 2.0 - 0.5), 2.0 - 4.0 * t, 0.0))
			uvs.append(Vector2(t, j / 2.0))
	for r in rows - 1:
		for j in 2:
			var q := r * 3 + j
			idx.append_array([q, q + 1, q + 3, q + 1, q + 4, q + 3])
	var arr := []
	arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = verts
	arr[Mesh.ARRAY_TEX_UV] = uvs
	arr[Mesh.ARRAY_INDEX] = idx
	var rest := ArrayMesh.new()
	rest.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	var ribbon = ClassDB.instantiate("PhysXCloth3D")
	ribbon.simulation_mode = 2
	ribbon.source_mesh = rest
	ribbon.pin_mode = 0
	ribbon.pinned_vertices = PackedInt32Array([1, rows * 3 - 2])   # tied: held at its middle, free to turn
	ribbon.stiffness = 0.8
	ribbon.bend_stiffness = 0.05
	ribbon.density = 0.15
	ribbon.drag = 0.72
	ribbon.lift = 0.3
	ribbon.wind_turbulence = 0.2
	ribbon.substeps = 40                 # a long thin strip needs them to carry its load without solver stretch
	ribbon.tear_factor = 1.07             # holds in the breeze, parts in about 11 m/s (get_max_strain)
	# local +Y along its line (row 0 at the first post), +X up across its width, +Z its face
	ribbon.basis = Basis(Vector3.UP, -line, Vector3.UP.cross(-line))
	ribbon.position = mid + Vector3(0, 1.06, 0)
	ribbon.material_override = rib_mat
	add_child(ribbon)

	# Flag: a 24 x 16 grid on its pole, checked so its texture shows through the rip.
	box(Vector3(0.08, 3.2, 0.08), Vector3(-3.2, 1.6, -2.6), post_mat)
	var check := Image.create(8, 8, false, Image.FORMAT_RGB8)
	for x in 8:
		for y in 8:
			check.set_pixel(x, y, Color(0.85, 0.22, 0.16) if (x + y) % 2 == 0 else Color(0.92, 0.9, 0.86))
	var flag_mat := mat(Color(1, 1, 1), 0.7)
	flag_mat.albedo_texture = ImageTexture.create_from_image(check)
	flag_mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	flag_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	var flag = ClassDB.instantiate("PhysXCloth3D")
	flag.simulation_mode = 2
	flag.grid_size = Vector2(1.8, 1.1)
	flag.grid_columns = 24
	flag.grid_rows = 16
	flag.pin_mode = 3 # left edge
	flag.wind_turbulence = 0.6
	flag.tear_factor = 1.6
	flag.position = Vector3(-2.26, 2.6, -2.6)
	flag.material_override = flag_mat
	add_child(flag)

	# The wind: a breeze, then a gale from 2.5 s.
	var clock := [0.0]   # simulated seconds (movie capture runs off the wall clock)
	var blow := func() -> void:
		clock[0] += 1.0 / Engine.physics_ticks_per_second
		var tt: float = clock[0]
		var u := lerpf(3.0, 22.0, clampf((tt - 2.5) / 2.0, 0.0, 1.0))
		ribbon.wind = wind_dir * u
		flag.wind = wind_dir * u
	get_tree().physics_frame.connect(blow)
