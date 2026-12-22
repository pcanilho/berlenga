extends SceneTree
# Ground decals by where they gather (GroundDecalScatter3D over RoadRelief3D, docs/ideas/ground-decals.md). Headless:
#   godot --headless --path docs/bench/street_water -s decals_test.gd
# A 200 m two-lane street; one set per placement; checks each set's marks lie where the rules put them, against the
# measured figures: the drip strip (under 0.6 m wide), the queue boost, kerb dirt (90% within 0.3 m, Sartor and Boyd
# 1972; 58 to 73% within 0.6 m with parking, Pitt 1979), one cover per inlet, and the same marks on every build.
# Prints PASS/FAIL lines and quits.

var fails := 0
var frame := 0
var road
var scatter


func check(label: String, ok: bool, value) -> void:
	print(("PASS " if ok else "FAIL ") + label + " = " + str(value))
	if not ok:
		fails += 1


func make_set(placement: int, density: float, boost := 1.0) -> Resource:
	var s: Resource = ClassDB.instantiate("GroundDecalSet")
	s.placement = placement
	s.density = density
	s.stop_boost = boost
	s.size_min = Vector2(0.3, 0.3)
	s.size_max = Vector2(0.5, 0.5)
	return s


func _initialize() -> void:
	road = ClassDB.instantiate("RoadRelief3D")
	road.length = 200.0
	road.width = 7.0
	road.lanes = 2
	road.cell = 0.25
	road.collision = false
	road.inlet_spacing = 30.0
	root.add_child(road)
	scatter = ClassDB.instantiate("GroundDecalScatter3D")
	scatter.max_decals = 16384
	scatter.sets = [
		make_set(0, 200.0, 4.0), # 0 drips, queues before each lane's end
		make_set(1, 150.0), # 1 wheel paths
		make_set(2, 300.0), # 2 kerbs
		make_set(4, 1.0), # 3 inlets
		make_set(5, 80.0), # 4 lane joint
	]
	road.add_child(scatter)


func _process(_delta: float) -> bool:
	frame += 1
	if frame == 3:
		road.rebuild()
		scatter.rebuild()
		var p: PackedVector4Array = scatter.get_placements()
		var drips := []
		var wheels := []
		var kerbs := []
		var covers := 0
		var joints := []
		for v in p:
			match int(v.w):
				0: drips.append(v)
				1: wheels.append(v)
				2: kerbs.append(v)
				3: covers += 1
				4: joints.append(v)
		# Drips: within 0.3 m of a lane centre (the strip under 0.6 m wide).
		var in_strip := 0
		for v in drips:
			var dz := minf(absf(v.z - road.get_lane_center_z(0)), absf(v.z - road.get_lane_center_z(1)))
			if dz < 0.3:
				in_strip += 1
		check("drips inside the lane's 0.6 m strip (share, want >= 0.9)", in_strip >= 0.9 * drips.size(), snappedf(in_strip / float(maxi(drips.size(), 1)), 0.001))
		# Queue boost: right-hand traffic, the +Z lane queues before x = 200, the -Z lane before x = 0.
		var near := 0
		var mid := 0
		for v in drips:
			var plus: bool = v.z > 0.0
			var to_end: float = (200.0 - v.x) if plus else v.x
			if to_end < 14.0:
				near += 1
			elif to_end > 60.0 and to_end < 74.0:
				mid += 1
		var ratio := near / float(maxi(mid, 1))
		check("drips in the last 14 m before the lane's stop vs mid-road (want about 4)", ratio > 2.8 and ratio < 5.5, snappedf(ratio, 0.01))
		# Wheel paths: within 0.25 m of a wheel path.
		var on_path := 0
		for v in wheels:
			var best := INF
			for l in 2:
				for side in [-1, 1]:
					best = minf(best, absf(v.z - road.get_wheel_path_z(l, side, v.x)))
			if best < 0.25:
				on_path += 1
		check("wheel-path marks within 0.25 m of a wheel path (share, want >= 0.95)", on_path >= 0.95 * wheels.size(), snappedf(on_path / float(maxi(wheels.size(), 1)), 0.001))
		# Kerbs, no parking: 90% within 0.3 m (Sartor and Boyd).
		var within := 0
		for v in kerbs:
			if 3.5 - absf(v.z) < 0.3:
				within += 1
		var share := within / float(maxi(kerbs.size(), 1))
		check("kerb dirt within 0.3 m of the kerb, no parking (want about 0.9)", share > 0.85 and share < 0.95, snappedf(share, 0.001))
		check("one cover per built inlet", covers == road.get_built_inlets().size() and covers > 0, "%d of %d" % [covers, road.get_built_inlets().size()])
		var on_joint := 0
		for v in joints:
			if absf(v.z) < 0.1:
				on_joint += 1
		check("joint cracks on the lane joint (share within 0.1 m, want >= 0.95)", on_joint >= 0.95 * joints.size() and joints.size() > 0, snappedf(on_joint / float(maxi(joints.size(), 1)), 0.001))
		# Same marks on every build.
		scatter.rebuild()
		check("the same marks on a rebuild", scatter.get_placements() == p, p.size())
		# Parking: 58 to 73% within 0.6 m (Pitt).
		scatter.parked_kerbs = true
		scatter.rebuild()
		within = 0
		var n := 0
		for v in scatter.get_placements():
			if int(v.w) == 2:
				n += 1
				if 3.5 - absf(v.z) < 0.6:
					within += 1
		share = within / float(maxi(n, 1))
		check("kerb dirt within 0.6 m of the kerb with parked cars (Pitt: 0.58 to 0.73, with sampling noise)", share > 0.58 and share < 0.77, snappedf(share, 0.001))
		print("decals_test: %d failures" % fails)
		quit(1 if fails > 0 else 0)
	return false
