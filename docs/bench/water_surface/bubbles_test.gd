extends SceneTree
# Bubbles in the water (PhysXWaterBubbles3D, docs/ideas/water.md "Bubbles"). Run (lavapipe works):
#   xvfb-run -a godot --path docs/bench/water_surface --rendering-driver vulkan -s bubbles_test.gd
# 1. Rise speed against measured terminal speeds of air bubbles in tap water (Clift, Grace and Weber 1978, the
#    contaminated-water curve; Davies and Taylor's caps), and Boyle's growth.
# 2. A flat sea with bodies: one still across the surface traps nothing, one moving fast through it does, one still
#    under water breathes only with the meta, one falling in throws a burst.
# Prints PASS/FAIL lines and quits.

# Diameter (mm) -> measured range (m/s).
const RISE := {1.0: [0.08, 0.14], 2.0: [0.17, 0.24], 5.0: [0.20, 0.26], 10.0: [0.22, 0.28], 40.0: [0.40, 0.48]}

var fails := 0
var frame := 0
var sea: PhysXWaterSurface3D
var bubbles: PhysXWaterBubbles3D
var body: Node3D
var mark := 0


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


func _initialize() -> void:
	for d in RISE:
		var u := PhysXWaterBubbles3D.rise_speed(d * 0.0005)
		check("rise speed at %.0f mm across (m/s, measured %.2f to %.2f)" % [d, RISE[d][0], RISE[d][1]], u >= RISE[d][0] and u <= RISE[d][1], snappedf(u, 0.001))
	var r := PhysXWaterBubbles3D.radius_at_depth(0.001, 10.33)
	check("radius at 10 m for 1 mm at the surface (Boyle, 0.79 mm)", absf(r - 0.000794) < 0.00001, snappedf(r * 1000.0, 0.001))

	var cam := Camera3D.new()
	cam.position = Vector3(0, -2, 8)
	root.add_child(cam)
	sea = PhysXWaterSurface3D.new()
	sea.domain_size = Vector2(64, 64)
	sea.grid_resolution = 64
	sea.wave_amplitude = 0.0
	sea.follow_weather = false
	sea.shore_waves = false
	root.add_child(sea)
	bubbles = PhysXWaterBubbles3D.new()
	sea.add_child(bubbles)
	body = Node3D.new()
	body.add_to_group("world_contact")
	body.set_meta("touch_radius", 0.3)
	body.position = Vector3(0, 0, 0)
	root.add_child(body)


func _physics_process(delta: float) -> bool:
	frame += 1
	# Frames 1-60: still across the surface. 61-120: 3 m/s through it (Froude 1.7). 121-180: still 2 m under.
	# 181-420: breathing there. 421-: dropped from 2 m above.
	if frame > 60 and frame <= 120:
		body.position.x += 3.0 * delta
	if frame == 60:
		check("a body still across the surface traps no air", bubbles.get_emitted_count() == 0, bubbles.get_emitted_count())
		mark = bubbles.get_emitted_count()
	if frame == 120:
		var n := bubbles.get_emitted_count() - mark
		check("a body moving through the surface at 3 m/s trails bubbles", n > 20, n)
		body.position = Vector3(0, -2, 0)
		mark = bubbles.get_emitted_count()
	if frame == 180:
		var n := bubbles.get_emitted_count() - mark
		check("a body still under water without bubble_breath makes none", n == 0, n)
		body.set_meta("bubble_breath", true)
		mark = bubbles.get_emitted_count()
	if frame == 420:
		var n := bubbles.get_emitted_count() - mark
		check("a breathing body under water breathes out a breath of bubbles (4 s, 10 to 400)", n >= 10 and n <= 400, n)
		body.remove_meta("bubble_breath")
		body.position = Vector3(5, 2, 0)
		mark = bubbles.get_emitted_count()
	if frame > 420 and frame <= 480:
		body.position.y -= 6.0 * delta
	if frame == 480:
		var n := bubbles.get_emitted_count() - mark
		check("a body falling in at 6 m/s throws a burst", n > 100, n)
		print("bubbles_test: %d failures" % fails)
		quit(1 if fails > 0 else 0)
	return false
