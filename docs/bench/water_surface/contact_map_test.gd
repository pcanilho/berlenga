extends SceneTree
# The rock contact foam's map (PhysXWaterSurface3D contact_foam, docs/ideas/water.md "Rock contact foam") as the camera
# walks. Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan -s contact_map_test.gd
# 1. A pool with rocks: the map a worker builds after a move is, pixel for pixel, the one built at once at the start,
#    its picture and its place change together, and it comes after the same number of steps each time.
# 2. A turned wind gives the rocks another lee without a new measure.
# 3. A lake far from the camera measures nothing until the camera comes near.
# Prints PASS/FAIL lines and quits.

const EXTENT := 64.0
const A := Vector3(0.0, 12.0, 0.0)
const B := Vector3(16.0, 12.0, 0.0) # two eighths of the square further
const LAKE := Vector3(600.0, 0.0, 0.0)

var fails := 0
var cam: Camera3D
var pool: PhysXWaterSurface3D
var lake: PhysXWaterSurface3D


func check(label: String, ok: bool, value) -> void:
	print("%s %s = %s" % ["PASS" if ok else "FAIL", label, value])
	if not ok:
		fails += 1


func water(at: Vector3, drawn: float) -> PhysXWaterSurface3D:
	var w := PhysXWaterSurface3D.new()
	w.domain_size = Vector2(96.0, 96.0)
	w.ocean_domain_size = Vector2(drawn, drawn)
	w.follow_weather = false
	w.wind_direction = Vector2(1.0, 0.0)
	w.contact_foam_extent = EXTENT
	w.position = at
	root.add_child(w)
	return w


func rock(at: Vector3, size: Vector3, turn: float) -> void:
	var body := StaticBody3D.new()
	var shape := CollisionShape3D.new()
	var box := BoxShape3D.new()
	box.size = size
	shape.shape = box
	body.add_child(shape)
	body.position = at
	body.rotation = Vector3(0.0, turn, 0.2 * turn)
	root.add_child(body)


func shown(w: PhysXWaterSurface3D) -> Array:
	var m := w.get_water_material()
	var tex: Texture2D = m.get_shader_parameter("contact_foam_tex")
	return [tex.get_image().get_data() if tex != null else PackedByteArray(), m.get_shader_parameter("contact_center")]


# Steps until the map's place changes and the water calls it ready.
func settle(w: PhysXWaterSurface3D) -> int:
	var steps := 0
	while steps < 400:
		await physics_frame
		steps += 1
		if steps > 2 and w.is_contact_foam_ready():
			break
	return steps


func _initialize() -> void:
	RenderingServer.render_loop_enabled = false # nothing here is judged by the drawn frame
	cam = Camera3D.new()
	cam.position = A
	cam.rotation = Vector3(-PI / 2.0, 0.0, 0.0) # straight down: the map lies round the camera itself
	root.add_child(cam)
	pool = water(Vector3.ZERO, 96.0)
	lake = water(LAKE, 400.0)
	for at: Vector3 in [Vector3.ZERO, LAKE]:
		rock(at + Vector3(4.0, 0.0, 3.0), Vector3(3.0, 6.0, 5.0), 0.4)
		rock(at + Vector3(-9.0, 0.0, -6.0), Vector3(6.0, 4.0, 2.0), 1.1)
		rock(at + Vector3(12.0, -2.2, -10.0), Vector3(4.0, 4.0, 4.0), 0.0) # 0.2 m under the surface: washes
	run()


func run() -> void:
	while not pool.is_contact_foam_ready():
		await physics_frame
	var at_a := shown(pool)
	var cells := pool.get_contact_foam_cells()
	check("the pool's map holds the rocks", cells > 100, cells)
	check("a lake 600 m away is ready without a ray", lake.is_contact_foam_ready() and lake.get_contact_foam_rays() == 0, lake.get_contact_foam_rays())

	# Picture and place together: while the camera has moved on, what is shown is one whole map or the next.
	cam.position = B
	var steps_b := 0
	var torn := 0
	while steps_b < 400:
		await physics_frame
		steps_b += 1
		var now := shown(pool)
		if (now[1] == at_a[1]) != (now[0] == at_a[0]):
			torn += 1
		if steps_b > 2 and pool.is_contact_foam_ready():
			break
	var at_b := shown(pool)
	check("the map follows the camera", at_b[1] != at_a[1], at_b[1])
	check("picture and place change together", torn == 0, torn)
	cam.position = A
	var steps_a: int = await settle(pool)
	var again := shown(pool)
	check("back again: the first map, pixel for pixel", again[0] == at_a[0] and again[1] == at_a[1], again[1])
	cam.position = B
	var steps_b2: int = await settle(pool)
	check("the same map again at the other place", shown(pool)[0] == at_b[0], steps_b2)
	check("after the same number of steps", steps_b2 == steps_b, [steps_b, steps_b2, steps_a])

	var rays := pool.get_contact_foam_rays()
	pool.wind_direction = Vector2(0.0, 1.0)
	await settle(pool)
	var turned := shown(pool)
	check("a turned wind: another lee", turned[0] != at_b[0], pool.get_contact_foam_rays() == rays)
	var same := true
	for i in range(0, turned[0].size(), 4):
		if turned[0][i] != at_b[0][i] or turned[0][i + 1] != at_b[0][i + 1] or turned[0][i + 2] != at_b[0][i + 2]:
			same = false
			break
	check("a turned wind: the same rocks", same, turned[1])
	pool.wind_direction = Vector2(1.0, 0.0)

	# The lake's first map comes as the camera does, over some steps and not in one.
	cam.position = LAKE + Vector3(0.0, 12.0, 0.0)
	var steps_lake: int = await settle(lake)
	check("the lake's map comes with the camera", lake.get_contact_foam_cells() > 100 and lake.get_contact_foam_rays() > 0, [steps_lake, lake.get_contact_foam_cells()])
	check("over several steps", steps_lake > 8, steps_lake)

	# Past the lake's ripple grid (48 m) and still over its drawn plane: measured like any other place.
	cam.position = LAKE + Vector3(-120.0, 12.0, 0.0)
	await settle(lake)
	check("the drawn plane past the ripple grid has its map", shown(lake)[1] == Vector2(LAKE.x - 120.0, 0.0), shown(lake)[1])
	print("RESULT %s" % ("PASS" if fails == 0 else "FAIL %d" % fails))
	quit(1 if fails > 0 else 0)
