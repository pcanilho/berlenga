extends Node3D
# A basin ringed by steep mountains at open-world scale (docs/ideas/steep-ranges.md, "City-scale ring"): how the
# generator, the ground mesh and the snow hold up when the world is tens of kilometres across, not 4 km.
#
#   godot --headless --path docs/bench/mountain_ring -- [options]           generate and report
#   godot --path docs/bench/mountain_ring --rendering-driver vulkan -- --view --out=ring.png [options]
#
# The ring: a horseshoe of raised uplift round a low basin, open over a gap to the south where the basin drains.
#   --size=M          world side in metres (56000)
#   --cell=M          generator cell (64)
#   --ring=M          radius of the ring's centre line (22000)
#   --band=M          width of the mountain band (6000)
#   --gap=DEG         the opening to the south, degrees of arc (60; 0 closes the ring and the basin drains over it)
#   --peak=M          highest ground over the basin floor (4000)
#   --floor-uplift=S  uplift share under the basin (0.03)
#   --glacial[=0]     ice ages wear the ring's valleys (on; =0 off), --ela=M (2600 over the floor by default)
#   --no-strata       one rock everywhere (no hard bands, no cliffs over 40 degrees)
#   --rock=DEG        the soft rock's critical slope (60, the ring's chosen walls, 30 Nov; the engine default is 40)
#   --city-walls      the chosen setup's nested 16 m runs on the walls nearest the city: 8 km squares on the inner
#                     face to the north, east and west (where the walls touch the city), --city-walls=cell,w to change
#   --map=out.png     shaded relief, 1 px per cell, rivers and falls
#   --landscape       the 1 m Landscape3D over the whole world: rebuild time, chunks, memory
#   --spacing=M       its vertex spacing (1)
#   --tree=0          with --landscape: the quadtree off (chunks only), for before/after
#   --batch=0         with --landscape: same-resolution neighbours drawn alone, not batched (default 32 quads a side)
#   --fly=N           with --landscape: N frames flying from the basin's centre towards the north face at --speed
#                     m/s (200), per-frame level update times
#   --still=N         with --landscape: N frames with the camera still; the ground's update should settle (picks,
#                     occluder builds and uploads, mesh builds and pages per 60 frames)
#   --view            a still: --cam=x,y,z --look=x,y,z (default: from the basin floor looking north at the face),
#                     --out=path.png, --pt [--spp=N], --res=WxH, --sun=elev,azimuth, --sun-window=0 (far sun shadows
#                     without their fine window round the camera)
#                     --occlusion=1 culls with the occlusion buffer (the ground as occluder unless --terrain-occluder=0),
#                     --props=N boxes scattered over the world for it to cull; the log gives objects and primitives drawn
#                     --far-cached=0 the far shadow cascades drawn whole each frame (far_cascades_cached off), --moving=N
#                     boxes moving every frame 4 to 12 km out, --shadow-max=M (20000); the log gives shadow pass counts
#   --sky-check       sky occlusion on a large world: the whole world at 8 m (as small worlds bake it) against the
#                     32 m whole-world grid plus the 8 m window round --focus=x,z (0,-17000 by default): times, memory
#                     and the view factor's difference inside the window
#   --check-params    asserts the physical defaults these systems use against their measured sources, then quits
#   --snow            a winter's snow baked over the whole world (SnowCover3D.bake_climate), --climate-res=N (256)

# A karst spring on a face (--face-spring): no stream sinks, only the spring's own base flow, as a cave spring fed from
# beyond the map would give (WorldCaves, as CaveNetwork3D answers it).
class FaceSpring extends WorldCaves:
	var mouth := Vector3()
	var out := Vector3()
	var base := 0.0
	func _get_swallets(_r: Rect2) -> Array:
		return []
	func _get_resurgences(r: Rect2) -> Array:
		return [{"id": 0, "position": mouth, "direction": out, "base_flow": base}] if r.has_point(Vector2(mouth.x, mouth.z)) else []


var args := {}
var caves: FaceSpring
var gen: TerrainGenerator3D
var landscape: Landscape3D
var cam: Camera3D
var sun: DirectionalLight3D
var floor_h := 0.0


func _log(s: String) -> void:
	print("[ring] ", s)


func _rss_mb() -> Array:
	# Resident and peak resident set from /proc (Linux), MB.
	var f := FileAccess.open("/proc/self/status", FileAccess.READ)
	if f == null:
		return [0.0, 0.0]
	var rss := 0.0
	var hwm := 0.0
	while not f.eof_reached():
		var line := f.get_line()
		if line.begins_with("VmRSS:"):
			rss = float(line.split(":")[1].strip_edges().split(" ")[0]) / 1024.0
		elif line.begins_with("VmHWM:"):
			hwm = float(line.split(":")[1].strip_edges().split(" ")[0]) / 1024.0
	return [rss, hwm]


func _mem() -> String:
	var m := _rss_mb()
	return "rss %.0f MB, peak %.0f MB" % [m[0], m[1]]


# Physical defaults and the measured range each must sit in (Paulo, 30 Nov: every physical value from measured
# data). One line per value: PASS or FAIL, the value, the range and the source.
func _check_params() -> void:
	var gen := TerrainGenerator3D.new()
	var mat := TerrainMaterial3D.new()
	var fails := 0
	var checks := [
		# [name, value, low, high, source]
		["spring_infiltration (share of yield into a permeable band)", gen.spring_infiltration, 0.70, 0.80,
			"base flow index, permeable sandstone: Low Flow Studies Report 3 (1980) table 3.3"],
		["spring_recession (days)", gen.spring_recession, 1.0 / 0.043, 1.0 / 0.003,
			"Maillet coefficients 0.003-0.043 /day, hard-rock contact springs: Gargini et al. 2021, Hydrogeol. J. 29"],
		["canopy_specular as leaf refractive index", _ior_from_specular(mat.canopy_specular), 1.38, 1.42,
			"leaf material n about 1.4: PROSPECT, Jacquemoud and Baret 1990"],
	]
	for c in checks:
		var ok: bool = c[1] >= c[2] and c[1] <= c[3]
		if not ok:
			fails += 1
		_log("param %s %s = %.3f in [%.3f, %.3f] (%s)" % ["PASS" if ok else "FAIL", c[0], c[1], c[2], c[3], c[4]])
	_log("params: %d of %d match their sources" % [checks.size() - fails, checks.size()])
	gen.free()


# Godot's SPECULAR is F0 = 0.16 s^2; F0 = ((n - 1) / (n + 1))^2.
func _ior_from_specular(s: float) -> float:
	var r := sqrt(0.16 * s * s)
	return (1.0 + r) / (1.0 - r)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	_log("start, " + _mem())
	if args.has("check-params"):
		_check_params()
		get_tree().quit()
		return
	_generate()
	if args.has("face-spring"):
		_face_spring()
	if args.has("sky-check"):
		_sky_check()
	_report()
	if args.has("map"):
		_map(args["map"])
	if args.has("landscape") or args.has("view"):
		await _landscape()
	if args.has("snow"):
		_snow()
	if args.has("fly"):
		await _fly(int(args["fly"]))
	if args.has("still"):
		await _still(int(args["still"]))
	if args.has("view"):
		await _view()
	_log("done, " + _mem())
	if caves != null:
		WorldContracts.set_caves(null) # a script stub must not outlive the script language
	get_tree().quit()


# --- The ring -------------------------------------------------------------------------------------------------------

func _ring_points(r: float, gap_deg: float, step_deg: float) -> Array[Vector3]:
	# Angles from north (-Z) clockwise; the gap is centred on south (+Z, 180 degrees).
	var pts: Array[Vector3] = []
	var a0 := 180.0 + gap_deg * 0.5
	var a1 := 180.0 - gap_deg * 0.5 + 360.0
	if gap_deg <= 0.0:
		a0 = 0.0
		a1 = 360.0
	var a := a0
	while a <= a1 + 0.001:
		var t := deg_to_rad(a)
		# A ring that is not a circle: the radius wanders by a tenth over a few lobes, so the faces do not all stand
		# at one distance from the centre.
		var rr := r * (1.0 + 0.06 * sin(3.0 * t + 0.7) + 0.04 * sin(5.0 * t + 2.1))
		pts.append(Vector3(sin(t) * rr, 0, -cos(t) * rr))
		a += step_deg
	return pts


func _guide(n: String, mode: int, pts: Array[Vector3], width: float, strength: float) -> TerrainGuide3D:
	var g := TerrainGuide3D.new()
	g.name = n
	g.mode = mode
	g.width = width
	g.strength = strength
	var curve := Curve3D.new()
	for p in pts:
		curve.add_point(p)
	g.curve = curve
	g.position = -gen.position
	gen.add_child(g)
	return g


func _generate() -> void:
	var size := float(args.get("size", "56000"))
	var ring := float(args.get("ring", "22000"))
	var band := float(args.get("band", "6000"))
	var gap := float(args.get("gap", "60"))
	gen = TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.guide_preview = false
	gen.name = "Generator"
	gen.size = Vector2(size, size)
	if args.has("window"):
		# --window=cx,cz,w: only a w x w piece of the world round (cx, cz), guides where they were (the fine-cell test
		# for a nested run; its edges are plain edges, so judge the middle).
		var wv: PackedStringArray = args["window"].split(",")
		gen.size = Vector2(float(wv[2]), float(wv[2]))
		gen.position = Vector3(float(wv[0]), 0, float(wv[1]))
	gen.cell_size = float(args.get("cell", "64"))
	gen.seed = int(args.get("seed", "3"))
	gen.uplift = float(args.get("uplift", "3.0"))
	gen.base_uplift = float(args.get("floor-uplift", "0.03"))
	# The basin drains out through the gap to the south edge; no sea anywhere (the city is high and inland).
	gen.outlet_edges = TerrainGenerator3D.OUTLET_POSITIVE_Z
	gen.ocean_edges = 0
	gen.lake_count = 0
	gen.dunes_enabled = false
	gen.strata_enabled = not args.has("no-strata")
	# The ring's walls (Paulo, 30 Nov: "Rock 60 plus nested run near city"): the soft rock stands at 60 degrees.
	gen.critical_slope = float(args.get("rock", "60"))
	gen.cliff_ledge_spacing = float(args.get("ledges", "16"))
	gen.glacial_enabled = args.get("glacial", "1") != "0"
	gen.glacial_converged = false
	if args.has("refine"):
		gen.refine_steps = int(args["refine"])
	var noise := FastNoiseLite.new()
	noise.seed = 7
	noise.frequency = 1.0 / 6000.0
	noise.fractal_octaves = 3
	gen.uplift_noise = noise
	gen.uplift_noise_strength = 0.4
	# --gset=prop:value,prop:value: any generator property (bisecting a slow pass, A/B runs).
	if args.has("gset"):
		for kv in args["gset"].split(","):
			var p: PackedStringArray = kv.split(":")
			gen.set(p[0], str_to_var(p[1]))
	add_child(gen)
	# The ring: raised uplift along the horseshoe, a raised cosine across the band. The basin inside is scaled down,
	# so its floor stays gentle and the band's inner side rises from it as a wall.
	_guide("Ring", TerrainGuide3D.MODE_RAISE, _ring_points(ring, gap, 4.0), band, 1.0)
	var inner := ring - band * 0.5
	var basin: Array[Vector3] = [Vector3.ZERO]
	_guide("Basin", TerrainGuide3D.MODE_LOWER, basin, inner * 2.0 * 0.85, float(args.get("basin-share", "0.05")))
	var t := Time.get_ticks_msec()
	var peak := float(args.get("peak", "4000"))
	gen.max_height = peak # relief scaled: the outlet at the south edge is the zero
	if gen.glacial_enabled:
		gen.glacial_ela = float(args.get("ela", str(peak * 0.65)))
	gen.generate()
	_log("generate %d ms, grid %s, cell %.0f m, relief scale %.3f, %s" % [Time.get_ticks_msec() - t, gen.get_grid_size(), gen.cell_size, gen.get_relief_scale(), _mem()])
	_log("  stages (ms): glacial %.0f, runoff %.0f, water %.0f, droplet tiles %.0f, sky %.0f, sky light %.0f, sun horizon %.0f, write %.0f" % [gen.get_last_glacial_msec(), gen.get_last_runoff_msec(), gen.get_last_water_msec(), gen.get_last_tile_erosion_msec(), gen.get_last_sky_msec(), gen.get_last_sky_light_msec(), gen.get_last_sun_horizon_msec(), gen.get_last_write_msec()])
	floor_h = gen.get_height(Vector3.ZERO)
	if args.has("heights"):
		var hf := FileAccess.open(args["heights"], FileAccess.WRITE)
		hf.store_buffer(gen.get_height_image().get_data())
		hf.close()
	if args.has("city-walls"):
		var cw: PackedStringArray = str(args["city-walls"]).split(",")
		if cw.size() < 2:
			cw = PackedStringArray(["16", "8192"])
		var wall := ring - band * 0.5 # the inner face, centred in each square
		for c in [Vector2(0, -wall), Vector2(wall, 0), Vector2(-wall, 0)]:
			_nest(c.x, c.y, float(cw[1]), float(cw[0]))
	if args.has("nest"):
		# --nest=cx,cz,w,cell: a nested fine run (w x w at cell metres round (cx, cz)) in the world's own run; the
		# world's heights read it there.
		var nv: PackedStringArray = args["nest"].split(",")
		var nest: TerrainGenerator3D = gen.duplicate()
		nest.name = "Nest"
		nest.size = Vector2(float(nv[2]), float(nv[2]))
		nest.position = Vector3(float(nv[0]), 0, float(nv[1]))
		nest.cell_size = float(nv[3])
		if args.has("nest-blend"):
			nest.nest_blend = float(args["nest-blend"])
		add_child(nest)
		nest.nest_parent = nest.get_path_to(gen)
		var tn := Time.get_ticks_msec()
		nest.generate()
		if args.has("nest-heights"):
			var nf := FileAccess.open(args["nest-heights"], FileAccess.WRITE)
			nf.store_buffer(nest.get_height_image().get_data())
			nf.close()
		_log("nest generate %d ms, grid %s, cell %.0f m, nested %s, %s" % [Time.get_ticks_msec() - tn, nest.get_grid_size(), nest.cell_size, nest.is_nested(), _mem()])


func _nest(cx: float, cz: float, w: float, cell: float) -> void:
	var nest: TerrainGenerator3D = gen.duplicate()
	nest.name = "Nest"
	nest.size = Vector2(w, w)
	nest.position = Vector3(cx, 0, cz)
	nest.cell_size = cell
	add_child(nest)
	nest.nest_parent = nest.get_path_to(gen)
	var tn := Time.get_ticks_msec()
	nest.generate()
	_log("nest at (%.0f, %.0f) generate %d ms, grid %s, cell %.0f m, %s" % [cx, cz, Time.get_ticks_msec() - tn, nest.get_grid_size(), cell, _mem()])


func _face_spring() -> void:
	# --face-spring=x,z,q: a cave spring of q m3/s on the steepest ground within 400 m of (x, z), at the middle of that
	# face's height: the fey district's fall, water out of the wall with no stream above it.
	var v: PackedStringArray = args["face-spring"].split(",")
	var c := Vector2(float(v[0]), float(v[1]))
	var best := Vector3()
	var best_s := -1.0
	var e := 4.0
	var x := c.x - 400.0
	while x <= c.x + 400.0:
		var z := c.y - 400.0
		while z <= c.y + 400.0:
			var gx := (gen.get_height(Vector3(x + e, 0, z)) - gen.get_height(Vector3(x - e, 0, z))) / (2.0 * e)
			var gz := (gen.get_height(Vector3(x, 0, z + e)) - gen.get_height(Vector3(x, 0, z - e))) / (2.0 * e)
			var sl := sqrt(gx * gx + gz * gz)
			if sl > best_s:
				best_s = sl
				best = Vector3(x, gen.get_height(Vector3(x, 0, z)), z)
			z += 8.0
		x += 8.0
	var gx2 := (gen.get_height(best + Vector3(e, 0, 0)) - gen.get_height(best - Vector3(e, 0, 0)))
	var gz2 := (gen.get_height(best + Vector3(0, 0, e)) - gen.get_height(best - Vector3(0, 0, e)))
	var out := Vector3(-gx2, 0, -gz2).normalized()
	caves = FaceSpring.new()
	caves.mouth = best
	caves.out = out
	caves.base = float(v[2]) if v.size() > 2 else 1.0
	WorldContracts.set_caves(caves)
	_log("face spring %.2f m3/s at %s, ground slope %.0f degrees, facing %s" % [caves.base, str(best), rad_to_deg(atan(best_s)), str(out)])


func _report() -> void:
	# Relief and steepness over the band, on the generator's own cells: the share of the band's ground past 45, 60
	# and 75 degrees, the highest point over the basin floor, and the inner wall's mean slope.
	var ring := float(args.get("ring", "22000"))
	var band := float(args.get("band", "6000"))
	var cs := gen.cell_size
	var r: Rect2 = gen.get_world_rect()
	var n := 0
	var s45 := 0
	var s60 := 0
	var s75 := 0
	var top := -1e9
	var top_at := Vector3.ZERO
	gen.begin_far_reads() # whole-band statistics at the cell size: no need to erode every droplet tile
	var x := r.position.x + cs
	while x < r.end.x - cs:
		var z := r.position.y + cs
		while z < r.end.y - cs:
			var d := Vector2(x, z).length()
			if absf(d - ring) < band * 0.6:
				var h := gen.get_height(Vector3(x, 0, z))
				var gx := (gen.get_height(Vector3(x + cs, 0, z)) - gen.get_height(Vector3(x - cs, 0, z))) / (2.0 * cs)
				var gz := (gen.get_height(Vector3(x, 0, z + cs)) - gen.get_height(Vector3(x, 0, z - cs))) / (2.0 * cs)
				var sl := rad_to_deg(atan(sqrt(gx * gx + gz * gz)))
				n += 1
				if sl > 45.0: s45 += 1
				if sl > 60.0: s60 += 1
				if sl > 75.0: s75 += 1
				if h > top:
					top = h
					top_at = Vector3(x, h, z)
			z += cs
		x += cs
	_log("basin floor %.0f m; highest %.0f m at %s (%.0f m over the floor)" % [floor_h, top, top_at, top - floor_h])
	_log("band slopes on %d cells: >45 %.1f%%, >60 %.1f%%, >75 %.2f%%" % [n, 100.0 * s45 / maxf(n, 1), 100.0 * s60 / maxf(n, 1), 100.0 * s75 / maxf(n, 1)])
	if args.has("stat"):
		# --stat=x0,z0,w,step: slopes over that square at that step (the same ground for runs at different cells).
		var sv: PackedStringArray = args["stat"].split(",")
		var x0 := float(sv[0])
		var z0 := float(sv[1])
		var sw := float(sv[2])
		var st := float(sv[3])
		var c := [0, 0, 0, 0, 0]
		var relief := Vector2(1e9, -1e9)
		var zz := z0
		while zz <= z0 + sw:
			var xx := x0
			while xx <= x0 + sw:
				var gx := (gen.get_height(Vector3(xx + st, 0, zz)) - gen.get_height(Vector3(xx - st, 0, zz))) / (2.0 * st)
				var gz := (gen.get_height(Vector3(xx, 0, zz + st)) - gen.get_height(Vector3(xx, 0, zz - st))) / (2.0 * st)
				var sl := rad_to_deg(atan(sqrt(gx * gx + gz * gz)))
				var hh := gen.get_height(Vector3(xx, 0, zz))
				relief = Vector2(minf(relief.x, hh), maxf(relief.y, hh))
				c[0] += 1
				if sl > 45.0: c[1] += 1
				if sl > 60.0: c[2] += 1
				if sl > 70.0: c[3] += 1
				if sl > 75.0: c[4] += 1
				xx += st
			zz += st
		_log("stat square slopes at %.0f m on %d points: >45 %.1f%%, >60 %.2f%%, >70 %.2f%%, >75 %.2f%%; heights %.0f..%.0f" % [st, c[0], 100.0 * c[1] / c[0], 100.0 * c[2] / c[0], 100.0 * c[3] / c[0], 100.0 * c[4] / c[0], relief.x, relief.y])
	# Profiles along four bearings from the centre out across the band: how the basin meets the wall.
	for bearing in [0.0, 90.0, 270.0, 315.0]:
		var dir := Vector2(sin(deg_to_rad(bearing)), -cos(deg_to_rad(bearing)))
		var row := ""
		var d := ring - band
		while d <= ring + band * 0.5:
			var p := dir * d
			row += " %.0f" % gen.get_height(Vector3(p.x, 0, p.y))
			d += band / 8.0
		_log("profile %3.0f deg from %.0f km, every %.0f m:%s" % [bearing, (ring - band) / 1000.0, band / 8.0, row])
	gen.end_far_reads()
	var t := Time.get_ticks_msec()
	var springs: Array = gen.get_contact_springs()
	var ts := Time.get_ticks_msec() - t
	var tw := Time.get_ticks_usec()
	var falls: Array = gen.get_waterfalls(float(args.get("min-area", "100000")), 5.0)
	_log("  get_waterfalls %.0f ms" % ((Time.get_ticks_usec() - tw) / 1000.0))
	var spray_img: Image = gen.get_spray_image()
	if spray_img:
		_log("  spray map %dx%d, hash %s" % [spray_img.get_width(), spray_img.get_height(), spray_img.get_data().hex_encode().md5_text() if spray_img.get_data().size() < 1 else _hash_bytes(spray_img.get_data())])
	var sp_sum := 0.0
	for f in falls:
		for o in [Vector3.ZERO, Vector3(7.3, 0, 3.1), Vector3(-21.7, 0, 11.9), Vector3(43.1, 0, -37.7)]:
			sp_sum += gen.get_spray_potential(f["bottom"] + o)
	_log("  spray probes %.9f" % sp_sum)
	var win_ok := true
	for q in [Vector3(-15000, 0, -15000), Vector3(0, 0, 0), Vector3(18000, 0, 9000)]:
		win_ok = win_ok and gen.update_spray_focus(q) and gen.get_spray_window_rect().has_point(Vector2(q.x, q.z))
	_log("  spray window follows the focus: %s (%s), %d blocks" % [win_ok, str(gen.get_spray_window_rect()), gen.get_spray_blocks()])
	var tall := 0.0
	var from_springs: Array = []
	for f in falls:
		tall = maxf(tall, float(f["height"]))
		if f.get("source", "") == "spring":
			from_springs.append(f)
	_log("waterfalls: %d, tallest %.0f m; contact springs %d (%d ms), %d of the falls start at one" % [falls.size(), tall, springs.size(), ts, from_springs.size()])
	springs.sort_custom(func(a, b): return float(a["mean"]) > float(b["mean"]))
	for i in mini(springs.size(), int(args.get("list", "8"))):
		var c: Dictionary = springs[i]
		_log("  spring %s: mean %.4f m3/s, recharge %.0f m2, at %s" % [c["id"], c["mean"], c["recharge_area"], str(c["position"])])
	from_springs.sort_custom(func(a, b): return float(a["height"]) > float(b["height"]))
	for i in mini(from_springs.size(), int(args.get("list", "8"))):
		var f: Dictionary = from_springs[i]
		var mo: PackedFloat32Array = f["discharge_months"]
		_log("  spring fall %s: %s, %.0f m, %s, %.3f m3/s (months %.3f..%.3f), band %d, top %s" % [f["id"], f["type"], f["height"], "free" if f["free_fall"] else "on the rock", f["discharge"], Array(mo).min(), Array(mo).max(), f["band"], str(f["top"])])


func _map(path: String) -> void:
	var gs: Vector2i = gen.get_grid_size()
	var r: Rect2 = gen.get_world_rect()
	var w := mini(gs.x, 2048)
	var px := r.size.x / w
	var img := Image.create(w, w, false, Image.FORMAT_RGB8)
	var lo := floor_h - 200.0
	var hi := floor_h + float(args.get("peak", "4000"))
	gen.begin_far_reads() # a whole-world relief map: no need to erode every droplet tile
	for j in w:
		for i in w:
			var x := r.position.x + (i + 0.5) * px
			var z := r.position.y + (j + 0.5) * px
			var h := gen.get_height(Vector3(x, 0, z))
			var hx := gen.get_height(Vector3(x + px, 0, z))
			var hz := gen.get_height(Vector3(x, 0, z + px))
			var nrm := Vector3(h - hx, px, h - hz).normalized()
			var shade := clampf(nrm.dot(Vector3(-0.5, 0.7, -0.5).normalized()), 0.0, 1.0)
			var e := clampf((h - lo) / (hi - lo), 0.0, 1.0)
			var c := Color(0.35, 0.42, 0.25).lerp(Color(0.55, 0.5, 0.45), smoothstep(0.1, 0.5, e)).lerp(Color(0.95, 0.95, 0.97), smoothstep(0.65, 0.8, e))
			img.set_pixel(i, j, c * (0.35 + 0.75 * shade))
	gen.end_far_reads()
	for f in gen.get_waterfalls(float(args.get("min-area", "100000")), 5.0):
		var tp: Vector3 = f["top"]
		var i := int((tp.x - r.position.x) / px)
		var j := int((tp.z - r.position.y) / px)
		for dj in range(-2, 3):
			for di in range(-2, 3):
				if i + di >= 0 and j + dj >= 0 and i + di < w and j + dj < w:
					img.set_pixel(i + di, j + dj, Color(1, 0.1, 0.1))
	img.save_png(path)
	_log("map %s, %d px, %.0f m a pixel" % [path, w, px])


# --- Ground ---------------------------------------------------------------------------------------------------------

func _landscape() -> void:
	# The levels are picked for the view's height in pixels: headless the window is 100 px unless set, which made
	# every headless run draw far too coarse a ground.
	var vres: PackedStringArray = args.get("res", "1280x720").split("x")
	get_window().size = Vector2i(int(vres[0]), int(vres[1]))
	cam = Camera3D.new()
	cam.far = 80000.0
	cam.near = 0.5
	add_child(cam)
	_place_camera()
	var t := Time.get_ticks_msec()
	landscape = Landscape3D.new()
	landscape.name = "Landscape"
	landscape.auto_rebuild = false
	landscape.spacing = float(args.get("spacing", "1"))
	landscape.lod_error = float(args.get("lod-error", "2"))
	landscape.collision_enabled = false
	landscape.lod_tree = args.get("tree", "1") != "0"
	landscape.batch_quads = int(args.get("batch", "32"))
	add_child(landscape)
	landscape.camera = landscape.get_path_to(cam)
	if args.has("view"):
		var tm := TerrainMaterial3D.new()
		tm.use_generator(gen)
		tm.update_shader()
		landscape.material = tm
		if args.has("canopy-test"):
			_canopy_test()
	landscape.source = landscape.get_path_to(gen)
	if args.has("lset"):
		# --lset=prop:value,...: Landscape3D properties (A/B of its relief and detail).
		for kv in args["lset"].split(","):
			var p: PackedStringArray = kv.split(":")
			landscape.set(p[0], str_to_var(p[1]))
	if args.has("mset") and landscape.material:
		# --mset=prop:value,...: the terrain material's properties.
		for kv in args["mset"].split(","):
			var p: PackedStringArray = kv.split(":")
			landscape.material.set(p[0], str_to_var(p[1]))
	landscape.rebuild()
	var st: Dictionary = landscape.get_stats()
	_log("landscape rebuild %d ms: chunks %d, unread %d, meshes %d, triangles %d, source %s ms, measure %s ms, %s" % [Time.get_ticks_msec() - t, st["chunks"], st["unread_chunks"], st["meshes"], st["triangles"], st["source_msec"], st["measure_msec"], _mem()])
	# The first frames: until the camera's fine chunks are read and their meshes are built.
	t = Time.get_ticks_msec()
	var frames := 0
	var still := 0
	var last_builds := -1
	while frames < 600:
		await get_tree().process_frame
		frames += 1
		st = landscape.get_stats()
		# Settled: nothing being read or built for 10 frames (update_usec is the last pick's, kept while the camera
		# stands still, so it cannot tell on its own).
		still = still + 1 if not bool(st.get("busy", false)) and int(st["mesh_builds"]) == last_builds else 0
		last_builds = int(st["mesh_builds"])
		if still >= 10:
			break
		if args.has("settle-log") and frames % 50 == 0:
			_log("  frame %d: update %d us, streamed %d, unread %d, pages %d, busy %s, builds %d" % [frames, st["update_usec"], st["chunks_streamed"], st["unread_chunks"], st.get("pages", 0), st.get("busy", false), st["mesh_builds"]])
	_log("last pick parts us (reset, tree walk, levels, restriction, reads, tiles, masks, batches, ready) %s" % str(st.get("pick_parts_usec", [])))
	_log("settled after %d frames, %d ms: triangles %d, instances %d (tiles %d, batches %d, tree depth %d), levels %s, streamed %d, update %d us, %s" % [frames, Time.get_ticks_msec() - t, st["triangles"], st["instances"], st["tiles"], st["batches"], st["tree_depth"], st["chunks_per_level"], st["chunks_streamed"], st["update_usec"], _mem()])


func _place_camera() -> void:
	var ring := float(args.get("ring", "22000"))
	var band := float(args.get("band", "6000"))
	var eye := Vector3(0, 0, -(ring - band) + 2500.0)
	var look := Vector3(0, 0, -ring)
	if args.has("cam"):
		var c: PackedStringArray = args["cam"].split(",")
		eye = Vector3(float(c[0]), float(c[1]), float(c[2]))
	else:
		eye.y = gen.get_height(eye) + 2.0
	if args.has("look"):
		var l: PackedStringArray = args["look"].split(",")
		look = Vector3(float(l[0]), float(l[1]), float(l[2]))
	else:
		look.y = gen.get_height(look) * 0.6 + eye.y * 0.4
	cam.position = eye
	cam.look_at(look)


func _still(n: int) -> void:
	var st0: Dictionary = landscape.get_stats()
	var sum := 0
	for i in n:
		var t := Time.get_ticks_usec()
		await get_tree().process_frame
		sum += Time.get_ticks_usec() - t
		if (i + 1) % 60 == 0 or i == n - 1:
			var st: Dictionary = landscape.get_stats()
			_log("still %d: picks %d, occluder builds %d (uploads %d, last %d us), mesh builds %d, pages loaded %d dropped %d, frame %.1f ms, busy %s" % [i + 1, st["picks"] - st0["picks"], st["occluder_builds"] - st0["occluder_builds"], st["occluder_uploads"] - st0["occluder_uploads"], st["occluder_usec"], st["mesh_builds"] - st0["mesh_builds"], st["pages_loaded"] - st0["pages_loaded"], st["pages_dropped"] - st0["pages_dropped"], sum / 1000.0 / 60.0, st["busy"]])
			st0 = st
			sum = 0
	if landscape.get_occluder_triangles() > 0:
		_log("still: occluder as kept equals one built from scratch: %s" % landscape.check_occluder())


func _fly(n: int) -> void:
	var speed := float(args.get("speed", "200"))
	var dir := -cam.global_transform.basis.z
	dir.y = 0.0
	dir = dir.normalized()
	var worst := 0
	var sum := 0
	var last_picks: int = landscape.get_stats()["picks"]
	var pick_n := 0
	var parts := []
	var pick_checks := 0
	var pick_bad := 0
	var fresh_checks := 0
	var fresh_bad := 0
	var skips0: int = landscape.get_stats()["pick_skips"]
	for i in n:
		var p := cam.position + dir * speed / 60.0
		p.y = maxf(p.y, gen.get_height(p) + 2.0)
		cam.position = p
		var t := Time.get_ticks_usec()
		await get_tree().process_frame
		var us := Time.get_ticks_usec() - t
		worst = maxi(worst, us)
		sum += us
		if i % 50 == 49:
			# The quadtree restriction as a worklist matches a scan of every tile (Landscape3D.check_pick).
			pick_checks += 1
			if not landscape.check_pick():
				pick_bad += 1
		elif i % 50 == 24 and landscape.get_stats()["pick_skips"] > 0:
			# While picks are skipped (Landscape3D pick_slack), a fresh pick gives what is held.
			fresh_checks += 1
			if not landscape.check_pick_fresh():
				fresh_bad += 1
		var sp: Dictionary = landscape.get_stats()
		if sp["picks"] != last_picks:
			last_picks = sp["picks"]
			pick_n += 1
			var pp: PackedFloat64Array = sp.get("pick_parts_usec", PackedFloat64Array())
			while parts.size() < pp.size():
				parts.append(0.0)
			for j in pp.size():
				parts[j] += pp[j]
	var st: Dictionary = landscape.get_stats()
	# Where a pick's time goes (Landscape3D pick_parts_usec), mean over the picks in the fly.
	var mean_parts := []
	for v in parts:
		mean_parts.append(int(v / maxi(pick_n, 1)))
	_log("fly: check_pick %d of %d match a full scan; %d camera moves skipped (slack %.2f m), check_pick_fresh %d of %d match" % [pick_checks - pick_bad, pick_checks, st["pick_skips"] - skips0, st["pick_slack"], fresh_checks - fresh_bad, fresh_checks])
	_log("fly: last restriction checks, splits, tiles walked %s" % str(st.get("pick_restrict_counts", "")))
	_log("fly: %d picks, mean us per part (reset, tree walk, levels, restriction, reads, tiles, masks, batches, ready) %s" % [pick_n, str(mean_parts)])
	_log("fly %d frames at %.0f m/s: mean %.1f ms, worst %.1f ms, update %d us, apply %d us, instances %d (tiles %d, batches %d), triangles %d, streamed %d, builds %d, %s" % [n, speed, sum / 1000.0 / n, worst / 1000.0, st["update_usec"], st["apply_usec"], st["instances"], st["tiles"], st["batches"], st["triangles"], st["chunks_streamed"], st["mesh_builds"], _mem()])
	if landscape.get_occluder_triangles() > 0:
		_log("fly: occluder as kept equals one built from scratch: %s, builds %d, uploads %d" % [landscape.check_occluder(), st["occluder_builds"], st["occluder_uploads"]])


# --- Snow -----------------------------------------------------------------------------------------------------------

func _snow() -> void:
	var size := float(args.get("size", "56000"))
	var climate := ClimateRecipe.new()
	climate.temperature_january = float(args.get("jan", "-4"))
	climate.temperature_july = float(args.get("jul", "14"))
	climate.precipitation = float(args.get("precip", "1200"))
	gen.climate_recipe = climate
	var snow := SnowCover3D.new()
	snow.name = "Snow"
	snow.resolution = 256
	add_child(snow)
	snow.height_source = snow.get_path_to(gen)
	var winter := SnowClimate.new()
	winter.recipe = climate
	snow.climate = winter
	var t := Time.get_ticks_msec()
	snow.bake_climate(Rect2(-size * 0.5, -size * 0.5, size, size), int(args.get("climate-res", "256")))
	var sw: PackedFloat32Array = winter.swe
	var covered := 0
	for v in sw:
		if v > 10.0:
			covered += 1
	_log("snow bake %d ms on %d cells (%.0f m), %.1f%% with over 10 mm, %s" % [Time.get_ticks_msec() - t, sw.size(), size / sqrt(float(sw.size())), 100.0 * covered / maxf(sw.size(), 1), _mem()])


# --- View -----------------------------------------------------------------------------------------------------------

func _view() -> void:
	var res: PackedStringArray = args.get("res", "1280x720").split("x")
	get_window().size = Vector2i(int(res[0]), int(res[1]))
	sun = DirectionalLight3D.new()
	add_child(sun)
	var se: PackedStringArray = args.get("sun", "35,150").split(",")
	sun.rotation_degrees = Vector3(-float(se[0]), float(se[1]), 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = float(args.get("shadow-max", "20000"))
	var env := WorldEnvironment.new()
	var e := Environment.new()
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	e.background_mode = Environment.BG_SKY
	e.sky = sky
	e.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	e.tonemap_mode = Environment.TONE_MAPPER_AGX
	if args.has("pt"):
		e.pathtracing_enabled = true
		e.pathtracing_sky_shader_enabled = true
		if args.has("spp"):
			ProjectSettings.set_setting("rendering/pathtracing/samples_per_pixel", int(args["spp"]))
	env.environment = e
	add_child(env)
	# Occlusion: the ground as occluder (Landscape3D.terrain_occluder) culls what ridges hide; props give it objects to cull.
	get_viewport().use_occlusion_culling = args.get("occlusion", "0") != "0"
	landscape.terrain_occluder = args.get("terrain-occluder", "1") != "0"
	_props(int(args.get("props", "0")))
	# Far cascades kept in two parts (on by default); --moving=N boxes that move every frame, among them.
	ProjectSettings.set_setting("rendering/lights_and_shadows/directional_shadow/far_cascades_cached", args.get("far-cached", "1") != "0")
	_movers(int(args.get("moving", "0")))
	var w := 0
	while args.has("pt") and RenderingServer.has_method("is_pathtracing_ready") and w < 400 and not RenderingServer.call("is_pathtracing_ready"):
		await get_tree().process_frame
		w += 1
	# On a large world the fine sky window round the camera, built before the shot.
	var vcam := get_viewport().get_camera_3d()
	if vcam and gen.is_sky_window_used():
		gen.update_sky_focus(vcam.global_position, true)
	# And the far sun shadows' fine window (--sun-window=0 leaves only the whole-world grid).
	gen.sun_shadow_window = args.get("sun-window", "1") != "0"
	if vcam and gen.is_sky_window_used() and gen.sun_shadow_window:
		var sw := 0
		while sw < 120 and not gen.update_sun_focus(vcam.global_position, true):
			await get_tree().process_frame
			sw += 1
	for i in int(args.get("frames", "64")):
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var out: String = args.get("out", "ring.png")
	get_viewport().get_texture().get_image().save_png(out)
	var vp := get_viewport().get_viewport_rid()
	_log("saved %s: occlusion %s, occluder %d triangles, objects %d, primitives %d, draw calls %d" % [out, get_viewport().use_occlusion_culling, landscape.get_occluder_triangles(), RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME), RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME), RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)])
	_log("shadow passes: objects %d, primitives %d, draw calls %d (shadow-max %s)" % [RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME), RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME), RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME), args.get("shadow-max", "20000")])


var movers: Array[MeshInstance3D] = []


# Boxes that slide back and forth over the basin floor 4 to 12 km out, by frame count (the same in every run).
func _movers(n: int) -> void:
	var mesh := BoxMesh.new()
	mesh.size = Vector3(40, 80, 40)
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	for i in n:
		var a := rng.randf_range(-1.2, 1.2) - PI * 0.5
		var r := rng.randf_range(4000.0, 12000.0)
		var m := MeshInstance3D.new()
		m.mesh = mesh
		m.position = cam.position + Vector3(cos(a) * r, 0.0, sin(a) * r)
		m.position.y = gen.get_height(m.position) + 40.0
		add_child(m)
		movers.append(m)


func _process(_delta: float) -> void:
	var f := Engine.get_process_frames()
	for i in movers.size():
		movers[i].position.x += 6.0 * sin(f * 0.05 + i)


# Boxes on the ground on a seeded scatter over the bowl and band, one instance each (occlusion culls per instance).
func _props(n: int) -> void:
	if n <= 0:
		return
	var size := float(args.get("size", "56000")) * 0.48
	var mesh := BoxMesh.new()
	mesh.size = Vector3(12, 24, 12)
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.55, 0.42, 0.3)
	mesh.material = mat
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for i in n:
		var p := Vector3(rng.randf_range(-size, size), 0.0, rng.randf_range(-size, size))
		p.y = gen.get_height(p) + 12.0
		var m := MeshInstance3D.new()
		m.mesh = mesh
		m.position = p
		add_child(m)


func _hash_bytes(b: PackedByteArray) -> String:
	var ctx := HashingContext.new()
	ctx.start(HashingContext.HASH_MD5)
	ctx.update(b)
	return ctx.finish().hex_encode()


# The fine sky window against the whole world at the fine spacing, at points inside the window (past its fade).
func _sky_check() -> void:
	var f: PackedStringArray = args.get("focus", "0,-17000").split(",")
	var focus := Vector3(float(f[0]), 0, float(f[1]))
	gen.sky_occlusion = true
	gen.sky_far_cell = 32.0
	var t := Time.get_ticks_msec()
	gen.generate()
	_log("sky check: whole world at %.0f m plus the window: generate %d ms, sky %.0f ms, window %s, %s" % [gen.get_sky_grid_cell(), Time.get_ticks_msec() - t, gen.get_last_sky_msec(), gen.is_sky_window_used(), _mem()])
	t = Time.get_ticks_msec()
	gen.update_sky_focus(focus, true)
	var win: Rect2 = gen.get_sky_window_rect()
	_log("sky check: window %s built in %d ms, %s" % [win, Time.get_ticks_msec() - t, _mem()])
	t = Time.get_ticks_msec()
	gen.update_sky_focus(focus + Vector3(128.0 * gen.sky_cell, 0, 0), true)
	_log("sky check: moving one tile east: %d ms" % (Time.get_ticks_msec() - t))
	gen.update_sky_focus(focus, true)
	t = Time.get_ticks_msec()
	gen.update_sky_focus(focus + Vector3(128.0 * gen.sky_cell, 0, 0), true)
	gen.update_sky_focus(focus, true)
	_log("sky check: one tile east and back again (tiles from the world cache): %d ms" % (Time.get_ticks_msec() - t))
	var pts: Array[Vector3] = []
	var near: PackedFloat32Array = []
	for j in 40:
		for i in 40:
			var p := Vector3(win.position.x + 600.0 + (win.size.x - 1200.0) * (i + 0.37) / 40.0, 0, win.position.y + 600.0 + (win.size.y - 1200.0) * (j + 0.61) / 40.0)
			pts.append(p)
			near.append(gen.get_sky_visibility(p))
	gen.sky_far_cell = gen.sky_cell # no window: the whole world at sky_cell, as before
	t = Time.get_ticks_msec()
	gen.generate()
	_log("sky check: whole world at %.0f m: generate %d ms, sky %.0f ms, window %s, %s" % [gen.get_sky_grid_cell(), Time.get_ticks_msec() - t, gen.get_last_sky_msec(), gen.is_sky_window_used(), _mem()])
	var diffs: Array[float] = []
	var sum := 0.0
	var vsum := 0.0
	for k in pts.size():
		var v: float = gen.get_sky_visibility(pts[k])
		var d := absf(near[k] - v)
		diffs.append(d)
		sum += d
		vsum += v
	diffs.sort()
	_log("sky check: view factor in the window against the whole fine grid: mean %.4f, p99 %.4f, max %.4f over %d points (mean view factor %.3f)" % [sum / diffs.size(), diffs[int(diffs.size() * 0.99)], diffs[-1], diffs.size(), vsum / pts.size()])


var canopy_textures: Array = []


func _canopy_test() -> void:
	# --canopy-test: a stand-in canopy map over the whole world (the canopy map contract's globals, as a
	# VegetationField3D publishes them), to see the terrain material's far forest band without a field: forest below
	# 2,600 m on slopes under 50 degrees, closure from two octaves of noise, 25 m tops, conifers higher up.
	var size := float(args.get("size", "56000"))
	var n := 1024
	var cell := size / n
	var noise := FastNoiseLite.new()
	noise.seed = 11
	noise.frequency = 1.0 / 1500.0
	noise.fractal_octaves = 3
	var m := Image.create(n, n, false, Image.FORMAT_RGBA8)
	var c := Image.create(n, n, false, Image.FORMAT_RGBA8)
	gen.begin_far_reads()
	for z in n:
		for x in n:
			var p := Vector3(-size * 0.5 + (x + 0.5) * cell, 0, -size * 0.5 + (z + 0.5) * cell)
			var h := gen.get_height(p)
			var gx := gen.get_height(p + Vector3(cell, 0, 0)) - gen.get_height(p - Vector3(cell, 0, 0))
			var gz := gen.get_height(p + Vector3(0, 0, cell)) - gen.get_height(p - Vector3(0, 0, cell))
			var slope := rad_to_deg(atan(sqrt(gx * gx + gz * gz) / (2.0 * cell)))
			var closure := clampf(0.55 + 0.7 * noise.get_noise_2d(p.x, p.z), 0.0, 1.0)
			closure *= clampf((2600.0 - h) / 300.0, 0.0, 1.0) * clampf((50.0 - slope) / 10.0, 0.0, 1.0)
			var conifer := clampf((h - 900.0) / 800.0, 0.0, 1.0)
			m.set_pixel(x, z, Color(closure, 25.0 / 64.0, conifer, 1.0))
			var col := Color(0.20, 0.30, 0.12).lerp(Color(0.10, 0.17, 0.10), conifer)
			c.set_pixel(x, z, Color(col.r, col.g, col.b, closure))
	gen.end_far_reads()
	var rs := RenderingServer
	canopy_textures = [ImageTexture.create_from_image(m), ImageTexture.create_from_image(c)] # kept: a freed texture's RID samples black
	rs.global_shader_parameter_set("terrain_canopy_map", canopy_textures[0].get_rid())
	rs.global_shader_parameter_set("terrain_canopy_color", canopy_textures[1].get_rid())
	rs.global_shader_parameter_set("terrain_canopy_rect", Vector4(-size * 0.5, -size * 0.5, size, size))
	# --tree-reach=M: as a VegetationField3D publishes where its trees end (0: none, the material's canopy_start).
	rs.global_shader_parameter_set("vegetation_tree_reach", float(args.get("tree-reach", "0")))
	_log("canopy test map %d x %d at %.0f m" % [n, n, cell])
