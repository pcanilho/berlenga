class_name GiantHair
## Grows the giant's groom: hair swept back from the brow, and a beard. The strands are then gathered into locks, each
## strand drawn towards the middle one of its lock more and more to its tip, as groom tools do (clumping).

const STRAND_POINTS := 16
## A lock's width on the scalp, in degrees.
const LOCK := 9.0
## The skull is a sphere stretched by this.
const SKULL := Vector3(0.88, 1.12, 0.95)


static func grow() -> HairGroom:
	var scalp := SphereMesh.new()
	scalp.radius = 2.02
	scalp.height = 4.04
	scalp.radial_segments = 48
	scalp.rings = 24
	# White grows. The middle column of a picture is the back of the head, its two edges the face.
	var hair := Image.create(64, 32, false, Image.FORMAT_L8)
	hair.fill_rect(Rect2i(0, 0, 64, 7), Color.WHITE)
	hair.fill_rect(Rect2i(14, 0, 36, 18), Color.WHITE)
	var beard := Image.create(64, 32, false, Image.FORMAT_L8)
	beard.fill_rect(Rect2i(0, 22, 11, 5), Color.WHITE)
	beard.fill_rect(Rect2i(54, 22, 10, 5), Color.WHITE)
	beard.fill_rect(Rect2i(8, 17, 4, 8), Color.WHITE)
	beard.fill_rect(Rect2i(53, 17, 4, 8), Color.WHITE)

	var points := PackedVector3Array()
	points.append_array(_locks(scalp, 5200, 5.0, hair, Vector3(0, 0.55, 0.84), 0.75, 0.55, 3))
	points.append_array(_locks(scalp, 2400, 2.9, beard, Vector3(0, 1, 0.2), 0.45, 0.75, 4))
	var counts := PackedInt32Array()
	counts.resize(points.size() / STRAND_POINTS)
	counts.fill(STRAND_POINTS)
	var groom := HairGroom.new()
	groom.strand_point_counts = counts
	groom.points = points
	return groom


static func _locks(scalp: Mesh, count: int, length: float, where: Image, crown: Vector3, comb: float, droop: float, seed_: int) -> PackedVector3Array:
	var grown := HairGroom.new()
	grown.grow_on_mesh(scalp, 0, count, length, STRAND_POINTS, where, crown, comb, droop, 0.05, 0.35, 0.10, seed_)
	var points := grown.points
	for s in range(0, points.size(), STRAND_POINTS):
		var out := points[s] * (SKULL - Vector3.ONE)
		for p in STRAND_POINTS:
			points[s + p] += out
	var middle := {} # lock -> the first point of its middle strand
	for s in range(0, points.size(), STRAND_POINTS):
		var root := points[s].normalized()
		var row := roundi(rad_to_deg(acos(clampf(root.y, -1.0, 1.0))) / LOCK)
		var around := maxi(roundi(360.0 * maxf(sin(deg_to_rad(row * LOCK)), 0.05) / LOCK), 1)
		var lock := row * 1000 + posmod(roundi(atan2(root.x, root.z) / TAU * around), around)
		if not middle.has(lock):
			middle[lock] = s
			continue
		var m: int = middle[lock]
		var apart := points[s] - points[m]
		var tight := 0.55 + 0.35 * absf(sin(lock * 12.9898))
		for p in range(1, STRAND_POINTS):
			var t := float(p) / (STRAND_POINTS - 1)
			var along := points[m + p] + apart * (1.0 - 0.75 * t)
			points[s + p] = points[s + p].lerp(along, smoothstep(0.0, 0.6, t) * tight)
	return points
