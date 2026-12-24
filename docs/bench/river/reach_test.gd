extends SceneTree
# Where a river answers for its water: PhysXRiver3D refuses places outside its reach without searching its curve, and must
# refuse none that lies in its water.
#
# godot --headless --path docs/bench/river --script res://reach_test.gd
# Sixteen winding rivers, nearly flat to steeper than 45 degrees, each asked at 6,000 places near and far, some high above
# it. The full search is done again here (the nearest point of the curve, then across the section): a place in the middle
# of the stream must have water, one past the banks none. Eight more double back on themselves in two places, where the
# nearest point's section runs along the river: a place far along it must have no water either. Every river must have an
# outline that turns most far places away.
# Then whole boxes (may_hold_water_in, what a batch of reads asks first): none that is refused may hold a place with water,
# and most of those off the stream must be refused. Prints REACH_RESULT PASS or FAIL.

func _initialize() -> void:
	_run()


func _run() -> void:
	const HALF := 2.5
	seed(5)
	var dice := RandomNumberGenerator.new() # the boxes' own, so that the places above stay the same
	dice.seed = 7
	var missed := 0
	var stray := 0
	var wet := 0
	var far_wet := 0
	var bare := 0
	var boxes := 0
	var boxes_refused := 0
	var boxes_wrong := 0
	for r in 24:
		var doubles := r >= 16
		var steep: float = [0.02, 0.2, 0.8, 2.0][r % 4]
		var curve := Curve3D.new()
		var p := Vector3.ZERO
		var heading := randf() * TAU
		for i in 10:
			var d := Vector3(cos(heading), 0, sin(heading))
			if doubles and i % 4 == 2:
				curve.add_point(p) # a corner, almost straight back
				heading += PI * randf_range(0.8, 0.97)
				d = Vector3(cos(heading), 0, sin(heading))
			else:
				curve.add_point(p, -d * 12.0, d * 12.0)
			p += d * randf_range(25.0, 60.0) + Vector3.DOWN * randf() * 45.0 * steep
			heading += randf_range(-1.2, 1.2)
		var river := PhysXRiver3D.new()
		river.curve = curve
		river.snap_to_ground = false
		river.discharge = 6.0
		river.default_width = 2.0 * HALF
		river.depths = PackedFloat32Array([1.0])
		river.step_length = 1.0 + r % 3
		root.add_child(river)
		river.rotation.y = r
		river.position = Vector3(r * 300.0, 10.0, -r * 77.0)
		for i in 3:
			await physics_frame
		river.rebuild()
		await physics_frame
		bare += 0 if river.has_lookup_outline() else 1
		var count := river.get_section_count()
		var length := curve.get_baked_length()
		var step := length / (count - 1)
		# The sections as the river lays them: a centre and the direction across at every step.
		var centres := PackedVector3Array()
		var sides := PackedVector3Array()
		for i in count:
			var at := i * step
			centres.push_back(curve.sample_baked(at, true))
			var along := curve.sample_baked(minf(at + 0.5 * step, length), true) - curve.sample_baked(maxf(at - 0.5 * step, 0.0), true)
			along.y = 0.0
			along = along.normalized()
			sides.push_back(Vector3(along.z, 0.0, -along.x))
		for k in 6000:
			var spread: float = [2.0, 12.0, 60.0, 250.0][k % 4]
			var local := curve.sample_baked(randf() * length) + Vector3(randfn(0.0, spread), randfn(0.0, spread), randfn(0.0, spread))
			if k % 8 == 4:
				local.y += 150.0 * randf() # high over the stream
			var s := curve.get_closest_offset(local)
			if s < step or s > length - step:
				continue
			var i := mini(int(s / step), count - 2)
			var t := clampf(s / step - i, 0.0, 1.0)
			var centre := centres[i].lerp(centres[i + 1], t)
			var side := sides[i].lerp(sides[i + 1], t).normalized()
			var rel := Vector3(local.x, 0, local.z) - Vector3(centre.x, 0, centre.z)
			var across := absf(rel.dot(side))
			var along := absf(rel.dot(Vector3(-side.z, 0, side.x)))
			var has := is_finite(river.sample_height(river.global_transform * local))
			if doubles and across < 0.6 * HALF and along > 0.5 * HALF + 0.5 * step:
				# In the water only by its nearest point's word: past the slope's own share of it, it must not be.
				if along > 2.0 * HALF + river.bank_margin + step + 5.0 * absf(local.y - curve.sample_baked(s).y):
					far_wet += 1 if has else 0
			elif across < 0.6 * HALF:
				wet += 1
				missed += 0 if has else 1
			elif across > HALF + river.bank_margin + 0.01:
				stray += 1 if has else 0
		for k in 400:
			var size := Vector3(dice.randf_range(1.0, 60.0), dice.randf_range(0.0, 12.0), dice.randf_range(1.0, 60.0))
			var spread: float = [5.0, 30.0, 120.0, 400.0][k % 4]
			var middle := river.global_transform * (curve.sample_baked(dice.randf() * length) + Vector3(dice.randfn(0.0, spread), dice.randfn(0.0, 0.2 * spread), dice.randfn(0.0, spread)))
			var box := AABB(middle - 0.5 * size, size)
			boxes += 1
			if river.may_hold_water_in(box):
				continue
			boxes_refused += 1
			for i in 64:
				if is_finite(river.sample_height(box.position + Vector3(dice.randf(), dice.randf(), dice.randf()) * size)):
					boxes_wrong += 1
					break
		river.free()
	var counts: Dictionary = PhysXRiver3D.get_lookup_counts()
	print("REACH boxes=%d refused=%d refused_with_water=%d" % [boxes, boxes_refused, boxes_wrong])
	print("REACH rivers=24 wet=%d missed=%d stray=%d far_wet=%d without_outline=%d asked=%d refused=%d found=%d" % [wet, missed, stray, far_wet, bare, counts.asked, counts.refused, counts.found])
	var good := wet > 5000 and missed == 0 and stray == 0 and far_wet == 0 and bare == 0 and boxes_wrong == 0 and boxes_refused > boxes / 4
	print("REACH_RESULT %s" % ("PASS" if good else "FAIL"))
	quit(0 if good else 1)
