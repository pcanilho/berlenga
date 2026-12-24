extends Node3D
# TreeGenerator bench: grows each species preset open-grown and in a closed stand, prints the
# measurements and generation cost, checks them, and renders lineups or single trees.
#
# godot --path docs/bench/trees --rendering-driver vulkan -- [options]
#   --test            grow every preset, print the table and PASS/FAIL, quit
#   --out=path.png    render (path traced unless --raster) and quit
#   --raster          raster only
#   --spp=N           path tracing samples (default 16)
#   --preset=N        one species (index into NAMES below); default: all of them in a row
#   --presets=a,b,c   several species
#   --stand=open|forest|both   growth setting (default both: open in front, forest-grown behind)
#   --seed=N          (default 1)
#   --view=side|crop|trunk  side: whole trees; crop: a 100% crop into the crown of the first tree;
#                     trunk: the first tree's bark at arm's length
#   --set=name:value  override a growth property on every preset, e.g. --set=shed_ratio:0.2
#   --view=fork       where the first limbs leave the first tree's stem (junctions)
#   --view=leaf       the crop view zoomed in to single leaves
#   --view=base|log  the first tree's foot (moss), or the last plant (the log with --decays)
#   --view=lichen     close on the first tree's lichen strands (env LV vertex, LDIST metres; trees.md 5h);
#                     env LSURF=wood: on its broken wood instead (trees.md 5j)
#   --day=N           day of year: leaves by season, from a stand-in climate (see season_for)
#   --litter          leaf litter on the ground round the first tree (roots sink into it)
#   --sun=EL,AZ       sun elevation and azimuth in degrees (default 35,35)
#   --pollards        a working willow pollard, a lapsed beech pollard and a hazel coppice stool
#                     side by side in winter grass (trees.md 5l), seen from 1.7 m, 10 m back
#   --sun-energy=E    sun energy (default 1.4; 0 for sky light only)
#   env GLAZE_HOURS=H  an ice storm H hours long before the shot: clear ice on every tree (trees.md 5be)
#   env CUTOUT="x,y,z,r[,floor]"  the camera cut-out to that target (raster and PT must agree)
#   env LATE_FROST=D  a hard late frost D days before the --day shot: the young leaves out then brown
#   env FIRE_AGE=Y [SCORCH=H]  a past fire Y years ago, crowns killed up to H m (default 30): needle cast
#   --cliff=STAND     a stand's cliff trees (trees.md 5bg): its (cliff) species' variants side by side, each on a grey
#                     face at its own angle (a stand-in for the rock: bench only), seen from the side and in front
#   --colonnade       a colonnade (trees.md 5az): five forest spruce on stilts in a row over one vanished log
#   --beaver          beaver work (trees.md 5au): a gnawed birch, fresh and old stumps (one resprouting), a felled stem
#   --thin-states     path traced through DLSS and Ray Reconstruction at --dlss=S (default 0.75), one sample a pixel, in one
#                     launch: the leaves as thin casters or not, at a shadow ray share of 0.25 and 0.1, and a reference that
#                     filters every ray, at 8 samples. Each: a still, 8 frames on end (flicker) and one after a pan, at
#                     --out's path with the state's name added (docs/ideas/thin-shadow-casters.md, "Tree leaves")
#   --decays          deadwood: each preset living, then decay classes 1-5, then a log (class 3)
#   --stands ...      stands and placement instead: see stands.gd
#   --wind ...        wind on rigged trees: see wind.gd
#   --storm ...       storm breaks and windthrow: see storm.gd
#   --shrubs ...      heath, scrub and hedge shrubs (gorse, broom, gum rockrose, kermes oak, lentisk, dwarf fan palm; hawthorn, blackthorn, hazel, field maple, dog rose; desert calligonum, white broom, saltbush) in their forms, hedges with --forms=5: see shrubs.gd

const NAMES := ["oak", "beech", "birch", "Scots pine", "Norway spruce", "hazel", "hawthorn", "lime", "sycamore maple",
		"ash", "horse chestnut", "black alder", "white willow", "European larch", "silver fir", "rowan", "elder", "holly", "yew", "box",
		"sugar maple", "red maple", "red oak", "white oak", "white pine", "hemlock", "American beech", "paper birch",
		"yellow birch", "witch-hazel", "mountain laurel", "gorse", "broom", "gum rockrose", "kermes oak", "lentisk", "dwarf fan palm", "stone pine", "cork oak", "holm oak", "wild olive", "maritime pine", "carob", "blackthorn", "field maple", "dog rose", "calligonum", "white broom", "saltbush", "date palm", "aspen", "black poplar", "wild cherry", "hornbeam", "sweet chestnut", "green alder", "camellia", "loropetalum", "azalea", "tea", "konara oak", "sawtooth oak"]
const SHRUBS := [5, 6, 16, 17, 18, 19, 29, 30, 31, 32, 33, 34, 35, 36, 43, 45, 46, 47, 48, 55, 56, 57, 58, 59] # Shrubs and evergreens that stay leafy low in a stand.
# Stem spacing in a mature stand (m), as in TreeGenerator's habitat table.
const STAND_SPACING := [9.0, 7.0, 5.0, 5.5, 4.5, 3.0, 3.0, 7.0, 7.0, 7.0, 9.0, 5.0, 7.0, 6.0, 5.0, 4.0, 3.0, 4.0, 5.0, 2.5,
		7.0, 6.0, 8.0, 9.0, 6.0, 5.0, 7.0, 4.5, 6.0, 3.0, 2.5, 1.6, 1.6, 1.4, 1.8, 2.2, 2.0, 9.0, 10.0, 7.0, 6.0, 6.0, 9.0, 2.5, 6.0, 2.0, 6.0, 5.0, 3.0, 8.0, 5.0, 9.0, 7.0, 6.0, 9.0, 2.0, 2.5, 2.0, 2.0, 2.0, 6.0, 6.0]
# Plausible heights (m) for the default ages: mature trees, shrubs at full size.
const HEIGHT_RANGE := [Vector2(12, 30), Vector2(14, 34), Vector2(10, 28), Vector2(12, 32), Vector2(14, 38), Vector2(2.5, 8), Vector2(3, 10),
		Vector2(12, 38), Vector2(12, 30), Vector2(14, 40), Vector2(12, 28), Vector2(10, 26), Vector2(10, 25), Vector2(15, 38),
		Vector2(15, 40), Vector2(5, 15), Vector2(2.5, 8), Vector2(4, 15), Vector2(5, 20), Vector2(1.5, 6),
		Vector2(15, 37), Vector2(12, 30), Vector2(15, 35), Vector2(15, 32), Vector2(18, 46), Vector2(15, 40), Vector2(15, 35),
		Vector2(12, 30), Vector2(15, 32), Vector2(3, 9), Vector2(1.5, 6), Vector2(1.0, 2.6), Vector2(1.0, 2.6),
		Vector2(1.0, 2.5), Vector2(0.5, 2.2), Vector2(1.0, 3.0), Vector2(0.4, 2.5), Vector2(10, 25), Vector2(6, 18), Vector2(6, 14), Vector2(3, 12), Vector2(15, 35), Vector2(5, 15), Vector2(1.5, 5), Vector2(6, 16), Vector2(1, 4), Vector2(0.8, 3), Vector2(1, 3.5), Vector2(0.8, 3), Vector2(8, 22),
		Vector2(12, 30), Vector2(18, 35), Vector2(12, 30), Vector2(12, 28), Vector2(15, 35), Vector2(1.0, 4.0),
		Vector2(1.5, 6), Vector2(1, 3), Vector2(1, 5), Vector2(1, 5),
		Vector2(10, 25), Vector2(10, 30)] # Grove shrubs: Flora of China heights (trees.md 5bo).

var junction_side := 1 # --junction-side=-1: the junction view from the limb's other side.
var test := false
var raster := false
var spp := 16
var out := ""
var preset := -1
var pick: Array = []
var stand := "both"
var seed := 1
var view := "side"
var overrides := {}
var cliff_stand := -1
var decays := false
var beaver := false
var colonnade := false
var litter := false
var pollards := false
var pollard_heights: Array[float] = []
var sun_dir := Vector2(-35, 35) # Elevation, azimuth (degrees).
var sun_energy := 1.4
var day := -1
var fails := 0
var thin_states := false # --thin-states
var dlss := 0.75 # --dlss=S, its scale.

func _ready() -> void:
	# Scanned bark detail (TreeGenerator.load_scan_set), from the art the landscape bench fetches (fetch_art.sh:
	# art/trees_scans); --bark-scans=0 draws the generated bark alone.
	if not ("--bark-scans=0" in OS.get_cmdline_user_args()):
		var bdir := ProjectSettings.globalize_path("res://").path_join("../landscape/art/trees_scans").simplify_path()
		print("bark scans: %d presets from %s" % [TreeGenerator.load_scan_set(bdir), bdir])
	if OS.has_environment("CUTOUT"):
		# env CUTOUT="x,y,z,radius[,floor]": the camera cut-out (BaseMaterial3D camera_cutout globals) to that target.
		var cv := OS.get_environment("CUTOUT").split_floats(",")
		RenderingServer.global_shader_parameter_set("camera_cutout", Vector4(cv[0], cv[1], cv[2], cv[3]))
		RenderingServer.global_shader_parameter_set("camera_cutout_floor", cv[4] if cv.size() > 4 else 0.0)
	if "--storm" in OS.get_cmdline_user_args():
		# Storm breaks and windthrow on rigged trees: storm.gd.
		var sargs := {}
		for a in OS.get_cmdline_user_args():
			var kv := a.trim_prefix("--").split("=", true, 1)
			sargs[kv[0]] = kv[1] if kv.size() > 1 else ""
		var sb: Node3D = load("res://storm.gd").new()
		add_child(sb)
		sb.run(sargs)
		return
	if "--wind" in OS.get_cmdline_user_args():
		# Wind on rigged trees: wind.gd.
		var wargs := {}
		for a in OS.get_cmdline_user_args():
			var kv := a.trim_prefix("--").split("=", true, 1)
			wargs[kv[0]] = kv[1] if kv.size() > 1 else ""
		var wb: Node3D = load("res://wind.gd").new()
		add_child(wb)
		wb.run(wargs)
		return
	if "--shrubs" in OS.get_cmdline_user_args():
		# Heath shrubs for placement: shrubs.gd.
		var hargs := {}
		for a in OS.get_cmdline_user_args():
			var kv := a.trim_prefix("--").split("=", true, 1)
			hargs[kv[0]] = kv[1] if kv.size() > 1 else ""
		var hb: Node3D = load("res://shrubs.gd").new()
		add_child(hb)
		hb.run(hargs)
		return
	if "--stands" in OS.get_cmdline_user_args():
		# Stands and placement: stands.gd.
		var args := {}
		for a in OS.get_cmdline_user_args():
			var kv := a.trim_prefix("--").split("=", true, 1)
			args[kv[0]] = kv[1] if kv.size() > 1 else ""
		var bench: Node3D = load("res://stands.gd").new()
		add_child(bench)
		bench.run(args)
		return
	for a in OS.get_cmdline_user_args():
		if a == "--test":
			test = true
		elif a == "--raster":
			raster = true
		elif a.begins_with("--spp="):
			spp = int(a.substr(6))
		elif a.begins_with("--out="):
			out = a.substr(6)
		elif a.begins_with("--preset="):
			preset = int(a.substr(9))
		elif a.begins_with("--presets="):
			for v in a.substr(10).split(","):
				pick.append(int(v))
		elif a.begins_with("--stand="):
			stand = a.substr(8)
		elif a.begins_with("--seed="):
			seed = int(a.substr(7))
		elif a.begins_with("--view="):
			view = a.substr(7)
		elif a == "--thin-states":
			thin_states = true
		elif a.begins_with("--dlss="):
			dlss = float(a.substr(7))
		elif a == "--decays":
			decays = true
		elif a == "--beaver":
			beaver = true
		elif a == "--colonnade":
			colonnade = true
		elif a.begins_with("--cliff="):
			cliff_stand = int(a.substr(8))
		elif a == "--pollards":
			pollards = true
		elif a == "--litter":
			litter = true
		elif a.begins_with("--sun-energy="):
			sun_energy = float(a.substr(13))
		elif a.begins_with("--sun="):
			var sv := a.substr(6).split_floats(",")
			sun_dir = Vector2(-sv[0], sv[1])
		elif a.begins_with("--day="):
			day = int(a.substr(6))
		elif a.begins_with("--junction-side="):
			junction_side = int(a.substr(16))
		elif a.begins_with("--set="):
			var kv := a.substr(6).split(":")
			# "true"/"false" as 1/0: float("true") is 0, which silently turned a switch off.
			overrides[kv[0]] = 1.0 if kv[1] == "true" else (0.0 if kv[1] == "false" else float(kv[1]))
	if test:
		await _run_test()
		get_tree().quit(1 if fails > 0 else 0)
		return
	_build_scene()
	if thin_states:
		_render_thin_states()
	else:
		_render_later()

func _gen(p: int, forest: bool, s: int) -> Dictionary:
	var g := TreeGenerator.new()
	g.preset = p
	g.seed = s
	for k in overrides:
		g.set(k, bool(overrides[k]) if typeof(g.get(k)) == TYPE_BOOL else overrides[k])
	g.forest_shade = 0.6 if forest else 0.0
	if day >= 0:
		g.season = weather_season(day)
	# The spacing make_species() grows the stand form at: the stand spacing times 1.3.
	g.forest_spacing = STAND_SPACING[p] * 1.3
	var mesh := g.generate()
	var tris := 0
	var bark_tris := 0
	for i in mesh.get_surface_count():
		tris += mesh.surface_get_array_index_len(i) / 3
		if mesh.surface_get_name(i) == "bark":
			bark_tris += mesh.surface_get_array_index_len(i) / 3
	return {"mesh": mesh, "height": g.get_height(), "crown_radius": g.get_crown_radius(), "crown_base": g.get_crown_base(),
		"internodes": g.get_internode_count(), "leaves": g.get_leaf_count(), "dead": g.get_dead_branch_count(),
		"shed": g.get_shed_count(), "tris": tris, "bark_tris": bark_tris, "ms": g.get_generation_usec() / 1000.0,
		"capsules": g.get_collision_capsules(), "features": g.get_veteran_features()}

# The shared season state (WeatherMap3D.get_season(), section 2c) for a 0 C January / 18 C July
# climate at the weather's own latitude (46 N without a SkyClock) on a given day; the stand-in
# below if the weather module gives none.
static func weather_season(d: int) -> Dictionary:
	var w := WeatherMap3D.new()
	var c := ClimateRecipe.new()
	c.temperature_january = 0.0
	c.temperature_july = 18.0
	w.climate = c
	w.season_day = d
	var s := w.get_season()
	w.free()
	s = s if not s.is_empty() else season_for(d, 46.0)
	# env LATE_FROST=DAYS: a hard late frost DAYS days before the shot (WeatherMap3D.late_frost), the forcing
	# that night 50 K days short of today's.
	if OS.has_environment("LATE_FROST"):
		s["leaf_frost"] = 1.0
		s["leaf_frost_days"] = float(OS.get_environment("LATE_FROST"))
		s["leaf_frost_forcing"] = float(s.get("forcing", 0.0)) - 50.0
	return s

# A stand-in for WeatherMap3D.get_season() (docs/ideas/trees.md 2c): a temperate climate at
# 50 N, daily mean 0 C mid-January to 18 C mid-July, integrated from 1 Jan (forcing, degree days
# above 5 C), from 1 Nov (chilling, days of 0-5 C) and, once days shorten below 13.2 h after
# midsummer, Delpierre et al. 2009's senescence sum.
static func season_for(d: int, lat := 50.0) -> Dictionary:
	var temp := func(x: float) -> float: return 9.0 + 9.0 * cos(TAU * (x - 200.0) / 365.0)
	var photo := func(x: float) -> float:
		# Forsythe et al. 1995 (CBM model), day length with civil twilight 0.8333 deg.
		var th := 0.2163108 + 2.0 * atan(0.9671396 * tan(0.0086 * (x - 186.0)))
		var ph := asin(0.39795 * cos(th))
		var c := (sin(deg_to_rad(0.8333)) + sin(deg_to_rad(lat)) * sin(ph)) / (cos(deg_to_rad(lat)) * cos(ph))
		return 24.0 - 24.0 / PI * acos(clampf(c, -1.0, 1.0))
	var forcing := 0.0
	var senescence := 0.0
	var chilling := 0.0
	var started := false
	for x in range(1, d + 1):
		var t: float = temp.call(float(x))
		forcing += maxf(t - 5.0, 0.0)
		var p: float = photo.call(float(x))
		if x > 172 and p < 13.2:
			started = true
		if started:
			senescence += maxf(20.0 - t, 0.0) * pow(p / 13.2, 2.0)
	for x in (range(305, d + 1) if d >= 305 else range(305, 366) + range(1, d + 1)):
		var t: float = temp.call(float(x))
		if t >= 0.0 and t <= 5.0:
			chilling += 1.0
	return {"day_of_year": float(d), "latitude_deg": lat, "photoperiod_h": photo.call(float(d)), "forcing": forcing,
		"chilling": chilling, "senescence": senescence, "snow_depth": 0.0, "soil_frost": 0.0}

func _check(ok: bool, what: String) -> void:
	if not ok:
		fails += 1
	print(("PASS " if ok else "FAIL ") + what)

# Where a tree carries its leaves (trees.md 8n): leaf area by height in 40 slices, from the foliage triangles.
func _crown_profile(p: int, forest: bool, s: int) -> Dictionary:
	var g := TreeGenerator.new()
	g.preset = p
	g.seed = s
	g.needle_sprays = true
	g.shoot_instancing = false
	g.crown_occlusion = false
	g.forest_shade = 0.4 if forest else 0.0
	g.forest_spacing = STAND_SPACING[p] * 1.3
	var mesh: ArrayMesh = g.generate()
	var h := g.get_height()
	var area := PackedFloat32Array()
	area.resize(40)
	var total := 0.0
	var out_to := PackedFloat32Array()
	for i in mesh.get_surface_count():
		if mesh.surface_get_name(i).begins_with("bark") or mesh.surface_get_name(i) == "moss":
			continue
		var a := mesh.surface_get_arrays(i)
		var v: PackedVector3Array = a[Mesh.ARRAY_VERTEX]
		var ix: PackedInt32Array = a[Mesh.ARRAY_INDEX]
		for k in range(0, ix.size() - 2, 12): # Every fourth triangle.
			var t := [v[ix[k]], v[ix[k + 1]], v[ix[k + 2]]]
			var s2: float = (t[1] - t[0]).cross(t[2] - t[0]).length()
			var c: Vector3 = (t[0] + t[1] + t[2]) / 3.0
			area[clampi(int(c.y / h * 40.0), 0, 39)] += s2
			total += s2
			out_to.append(Vector2(c.x, c.z).length())
	out_to.sort()
	var base := 0
	var median := 0
	var sum := 0.0
	for b in 40:
		sum += area[b]
		if sum < 0.02 * total: base = b + 1
		if sum < 0.5 * total: median = b + 1
	# The longest bare stretch in the crown, below the narrow tip.
	var gap := 0
	var run := 0
	for b in range(base, 37):
		run = run + 1 if area[b] < 0.15 * total / (40 - base) else 0
		gap = maxi(gap, run)
	var thirds := [0.0, 0.0, 0.0] # Top, middle, bottom.
	for b in range(base, 40):
		thirds[2 - mini(2, (b - base) * 3 / (40 - base))] += area[b] / total
	return {"height": h, "base": base / 40.0, "median": median / 40.0, "gap": gap / 40.0, "thirds": thirds,
		"width": 2.0 * out_to[int(out_to.size() * 0.95)]}

func _test_crowns() -> void:
	for p in [0, 1, 2, 4, 13, 14]:
		if not pick.is_empty() and not p in pick:
			continue
		for s in [seed, 7]:
			var o := _crown_profile(p, false, s)
			_check(o.gap <= 0.101, "%s seed %d open-grown crown without a bare stretch (longest %.3f of the height)" % [NAMES[p], s, o.gap])
			_check(o.width < o.height * (1.0 if p < 3 else 0.45), "%s seed %d open-grown crown %.1f m across on %.1f m" % [NAMES[p], s, o.width, o.height])
			if p == 4: # Sterba, Dirnberger and Ritter 2019: 0.19, 0.42, 0.38 of the leaf area by thirds from the top.
				_check(absf(o.thirds[0] - 0.19) < 0.12 and absf(o.thirds[1] - 0.42) < 0.12 and absf(o.thirds[2] - 0.38) < 0.12,
						"Norway spruce seed %d leaf area by thirds of the crown %.2f, %.2f, %.2f (measured 0.19, 0.42, 0.38)" % [s, o.thirds[0], o.thirds[1], o.thirds[2]])
			var f := _crown_profile(p, true, s)
			_check(f.gap <= 0.101, "%s seed %d stand-grown crown without a bare stretch (longest %.3f of the height)" % [NAMES[p], s, f.gap])
			if p < 3: # Hagemeier and Leuschner 2019: most leaves at 0.78 of the height in oak, 0.70 beech, 0.80 birch.
				var want: float = [0.78, 0.70, 0.80][p]
				_check(absf(f.median - want) < 0.2, "%s seed %d stand-grown half its leaves above %.2f of the height (measured most at %.2f)" % [NAMES[p], s, f.median, want])

	# Tallest and widest measured on the stem their years allow (trees.md 8o; carob the mean open crown).
	var most := {37: Vector2(23.6, 15.4), 38: Vector2(16.2, 17.5), 39: Vector2(12.5, 17.5), 41: Vector2(26.7, 10.7), 42: Vector2(12.9, 8.3), 17: Vector2(15.0, 10.0)} # Width from the root: a leaning bole adds to it.
	for p in most:
		if not pick.is_empty() and not p in pick:
			continue
		for s in [seed, 7]:
			for forest in [false, true]:
				var o := _crown_profile(p, forest, s)
				_check(o.height <= most[p].x * 1.05 and o.width <= most[p].y * 1.15, "%s seed %d %s %.1f m tall, %.1f m across (measured to %.1f, %.1f)" % [NAMES[p], s, "stand-grown" if forest else "open-grown", o.height, o.width, most[p].x, most[p].y])
				_check(o.gap <= 0.126, "%s seed %d %s crown without a bare stretch (longest %.3f of the height)" % [NAMES[p], s, "stand-grown" if forest else "open-grown", o.gap])

func _run_test() -> void:
	_test_crowns()
	# Falling leaves (make_leaf_mesh, get_leaf_physics): a leaf at true size with its material,
	# broad leaves falling at 1-2 m/s.
	for lp in [0, 41]:
		var lm: ArrayMesh = TreeGenerator.make_leaf_mesh(lp, {}, 1)
		var lphys: Dictionary = TreeGenerator.get_leaf_physics(lp)
		_check(lm != null and lm.get_surface_count() == 1 and lm.surface_get_material(0) != null and lm.get_aabb().get_longest_axis_size() < 0.3, "%s leaf mesh: one surface with material, %.3f m" % [NAMES[lp], lm.get_aabb().get_longest_axis_size() if lm else 0.0])
		_check(float(lphys.terminal_speed_fresh) > 0.5 and float(lphys.terminal_speed_fresh) < 4.0, "%s leaf falls at %.1f m/s" % [NAMES[lp], float(lphys.terminal_speed_fresh)])
	print("species        stand   height  crown_r  crown_base  internodes  leaves   dead  shed  tris      bark      ms")
	for p in (pick if not pick.is_empty() else ([preset] if preset >= 0 else range(NAMES.size()))):
		var o := _gen(p, false, seed)
		var f := _gen(p, true, seed)
		for pair in [["open", o], ["forest", f]]:
			var d: Dictionary = pair[1]
			print("%-14s %-7s %6.1f  %7.1f  %10.1f  %10d  %6d  %5d  %4d  %8d  %8d  %6.0f" % [NAMES[p], pair[0], d.height, d.crown_radius, d.crown_base, d.internodes, d.leaves, d.dead, d.shed, d.tris, d.bark_tris, d.ms])
		var r: Vector2 = HEIGHT_RANGE[p]
		_check(o.height >= r.x and o.height <= r.y, "%s open-grown height %.1f m in %.0f-%.0f m" % [NAMES[p], o.height, r.x, r.y])
		if not p in SHRUBS and not p in [14, 25, 49]: # Shrubs and shade-tolerant fir and hemlock keep low foliage in a stand.
			_check(f.crown_base > o.crown_base, "%s forest-grown crown base %.1f m above open-grown %.1f m" % [NAMES[p], f.crown_base, o.crown_base])
		if p != 36 and p != 49: # Palms do not grow by shoots: their leaves are the same in a stand.
			_check(f.crown_radius < o.crown_radius, "%s forest-grown crown narrower (%.1f m vs %.1f m)" % [NAMES[p], f.crown_radius, o.crown_radius])
		if p == 37: # Stone pine: an umbrella about as wide as tall on a clear bole (trees.md 5y).
			_check(o.crown_radius * 2.0 > 0.75 * o.height and o.crown_base > 0.4 * o.height, "stone pine umbrella: crown %.1f m across on a %.1f m tall tree, crown base %.1f m" % [o.crown_radius * 2.0, o.height, o.crown_base])
		# The two trees' meshes go before the third is grown: a conifer's three at once (each some 8 GB to build under
		# lavapipe, its cluster builds on top) run a 15 GB machine out of memory.
		o.erase("mesh")
		f.erase("mesh")
		await RenderingServer.frame_post_draw
		var again := _gen(p, false, seed)
		_check(again.internodes == o.internodes and is_equal_approx(again.height, o.height), "%s deterministic for one seed" % NAMES[p])
		# Freed meshes leave the GPU (system memory under lavapipe) only when a frame is drawn: without one the
		# fifty presets' buffers pile up past 15 GB.
		o.clear(); f.clear(); again.clear()
		await RenderingServer.frame_post_draw
	_season_test()
	var other := _gen(0, false, seed + 1)
	var first := _gen(0, false, seed)
	_check(other.internodes != first.internodes, "oak seeds give different trees")

# Phenology (trees.md 2c): order of leaf-out and colour, bare winter crowns, evergreens unchanged.
func _season_test() -> void:
	var ls := func(p: int, d: int) -> Dictionary: return TreeGenerator.get_leaf_season(p, season_for(d))
	var summer: Dictionary = ls.call(0, 182)
	_check(summer.leaf_out == 1.0 and summer.autumn == 0.0 and summer.fallen_fraction == 0.0, "oak in full leaf on 1 July")
	var winter: Dictionary = ls.call(0, 20)
	_check(winter.leaf_out == 0.0 and winter.fallen_fraction == 1.0, "oak bare in January")
	var first := -1
	var order := []
	for p in [16, 5, 2, 10, 1, 0, 9]: # Elder, hazel, birch, horse chestnut, beech, oak, ash.
		for d in range(60, 200):
			if ls.call(p, d).leaf_out > 0.0:
				order.append(d)
				break
	var sorted := order.duplicate()
	sorted.sort()
	_check(order.size() == 7 and order == sorted and order[0] < order[6] - 10, "leaf-out order elder..ash, days %s" % str(order))
	_check(ls.call(21, 285).autumn > ls.call(0, 285).autumn, "red maple turns before oak (12 Oct: %.2f vs %.2f)" % [ls.call(21, 285).autumn, ls.call(0, 285).autumn])
	var late: Dictionary = ls.call(2, 330)
	_check(late.fallen_fraction > 0.9, "birch bare by late November (%.2f fallen)" % late.fallen_fraction)
	var real := weather_season(290)
	var mine := season_for(290, real.get("latitude_deg", 50.0))
	_check(absf(real.forcing - mine.forcing) < 0.1 * mine.forcing and absf(real.senescence - mine.senescence) < 0.15 * mine.senescence + 10.0,
			"WeatherMap3D season on 17 Oct matches the stand-in (forcing %.0f vs %.0f, senescence %.0f vs %.0f)" % [real.forcing, mine.forcing, real.senescence, mine.senescence])
	var pine: Dictionary = ls.call(3, 20)
	_check(pine.leaf_out == 1.0 and pine.fallen_fraction == 0.0, "Scots pine keeps its needles in January")
	var g := TreeGenerator.new()
	g.preset = 2
	g.generate()
	var full := g.get_leaf_count()
	g.season = season_for(20)
	var bare_mesh := g.generate()
	var bare := g.get_leaf_count()
	var bare_ok := bare_mesh != null and bare_mesh.get_surface_count() > 0
	g.season = season_for(300)
	g.generate()
	var thin := g.get_leaf_count()
	_check(bare == 0 and bare_ok and thin > 0 and thin < full, "birch leaves: summer %d, 27 Oct %d, January %d (bark still built)" % [full, thin, bare])

func _place(mesh: Mesh, pos: Vector3) -> void:
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.position = pos
	# Stilt-rooted trees (trees.md 5at): the ground is under the root tips, tree_base_lift below the origin.
	if mesh is Mesh and mesh.has_meta("tree_base_lift"):
		mi.position.y += float(mesh.get_meta("tree_base_lift"))
	add_child(mi)
	# env HIDE_SURF=name[,name]: hide those surfaces (e.g. climber_leaves, to see ivy stems).
	if OS.has_environment("HIDE_SURF"):
		var hide := OS.get_environment("HIDE_SURF").split(",")
		var none := StandardMaterial3D.new()
		none.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		none.albedo_color = Color(0, 0, 0, 0)
		for si in mesh.get_surface_count():
			if mesh.surface_get_name(si) in hide:
				mi.set_surface_override_material(si, none)

func _build_scene() -> void:
	var presets: Array = pick if not pick.is_empty() else ([preset] if preset >= 0 else range(NAMES.size()))
	var rows: Array = []
	if stand == "open" or stand == "both":
		rows.append(false)
	if stand == "forest" or stand == "both":
		rows.append(true)
	var x := 0.0
	var tallest := 0.0
	var first_info := {}
	var xs: Array[float] = []
	if decays:
		rows = [0, 1, 2, 3, 4, 5, 6]
	if cliff_stand >= 0:
		presets = []
		var sb: Biome = TreeGenerator.new().make_stand(cliff_stand, 4)
		var rock := StandardMaterial3D.new()
		rock.albedo_color = Color(0.42, 0.41, 0.38)
		rock.roughness = 0.9
		for sp in sb.species:
			if not String(sp.resource_name).ends_with("(cliff)"):
				continue
			var cx0 := 0.0
			for m in sp.meshes:
				var gs: Vector2 = m.get_meta("tree_ground_slope", Vector2())
				var a: AABB = m.get_aabb()
				cx0 += maxf(-a.position.x, 1.0) + 0.5
				_place(m, Vector3(cx0, 6.0, 0))
				var face := MeshInstance3D.new()
				var bm := BoxMesh.new()
				bm.size = Vector3(a.size.x + 1.0, 2.0, 24.0)
				face.mesh = bm
				face.material_override = rock
				# The level soil turned to the variant's angle (as the tree was): a slab whose top is the face through the foot.
				face.basis = Basis(Vector3(1, 0, 0), gs.x)
				face.position = Vector3(cx0 + 0.5 * (a.position.x + a.end.x), 6.0, 0) + face.basis * Vector3(0, -1.0, 0)
				add_child(face)
				xs.append(cx0)
				print("%s face %.0f deg: %.1f m tall, %.1f m wide" % [sp.resource_name, rad_to_deg(gs.x), a.size.y, a.size.x])
				cx0 += maxf(a.end.x, 1.0) + 0.5
				x = cx0
				tallest = maxf(tallest, a.size.y + 6.0)
			break
	if colonnade:
		presets = []
		# Five spruce that came up on one log 1.5 m apart (the field's slot jitter), all on its 0.8 m girth; the log's
		# tunnel along +X under the row, as VegetationField3D lines them up.
		var row := [[1, -3.05], [2, -1.45], [4, 0.0], [5, 1.6], [7, 3.0]]
		overrides["nurse_stilt"] = 0.8
		for t in row:
			var d := _gen(4, true, t[0])
			_place(d.mesh, Vector3(t[1], 0, 0.05 * (t[0] % 3 - 1)))
			print("spruce colonnade seed %d at %.2f: %.1f m tall, %d tris" % [t[0], t[1], d.height, d.tris])
		overrides.clear()
		xs.append(0.0) # The views centre on the middle tree.
	if beaver:
		presets = []
		# [preset, seed, beaver_cut, years, position]: a birch gnawed to its waist, a fresh stump, a stump three years
		# on (resprouting), an old grey stump, and a stem felled last autumn lying toward +X (the water).
		var work := [[2, 4, 1, 0.1, Vector3(0, 0, 0)], [2, 1, 2, 0.1, Vector3(2.2, 0, -0.9)], [2, 2, 2, 3.0, Vector3(4.6, 0, 0.4)],
				[2, 1, 2, 6.0, Vector3(6.8, 0, -0.7)], [2, 4, 3, 0.6, Vector3(-0.5, 0, 2.6)]]
		for t in work:
			overrides["years"] = 20.0
			overrides["beaver_cut"] = t[2]
			overrides["beaver_years"] = t[3]
			overrides["beaver_depth"] = 0.7
			var d := _gen(t[0], false, t[1])
			xs.append(t[4].x)
			_place(d.mesh, t[4])
			print("%s beaver %d at %.1f y: %.1f m tall, %d tris" % [NAMES[t[0]], t[2], t[3], d.height, d.tris])
		overrides.clear()
	if pollards:
		presets = []
		# Willow pollard cut every 6 years for 80, 3 years ago; beech last cut 60 years ago, its poles grown on into
		# limbs; hazel stool cut on an 8-year cycle, 3 years since the last.
		var trio := [[12, 2.2, 6, 3, 80], [1, 2.5, 14, 60, 160, 0.7], [5, 0.15, 8, 5, 60]]
		for i in trio.size():
			var t: Array = trio[i]
			overrides["cut_height"] = t[1]
			overrides["cut_cycle"] = t[2]
			overrides["cut_since"] = t[3]
			overrides["years"] = t[4]
			# A lapsed beech pollard of 160 years is a veteran (burls, hollows, epicormic shoots),
			# its smooth bark well grown with crust lichens.
			overrides["veteran"] = t[5] if t.size() > 5 else 0.0
			overrides["lichen_cover"] = 0.8 if t.size() > 5 else 1.0
			var d := _gen(t[0], false, seed)
			xs.append(5.0 * i)
			_place(d.mesh, Vector3(5.0 * i - (0.8 if i == 2 else 0.0), 0, 3.0 if i == 2 else 0.0))
			print("%s cut %.2f m: %.1f m tall, %d tris, %.0f ms" % [NAMES[t[0]], t[1], d.height, d.tris, d.ms])
			pollard_heights.append(d.height)
		overrides.clear()
		_add_winter_grass()
	for p in presets:
		var w := 0.0
		var infos := []
		for forest in rows:
			if decays:
				overrides["decay_class"] = mini(int(forest), 5) if int(forest) < 6 else (int(OS.get_environment("LOG_CLASS")) if OS.has_environment("LOG_CLASS") else 3) # LOG_CLASS: the log's decay class.
				overrides["fallen"] = int(forest) == 6
			var d := _gen(p, (stand == "forest") if decays else forest, seed)
			infos.append(d)
			w = max(w, d.crown_radius)
			tallest = max(tallest, d.height)
			if first_info.is_empty():
				first_info = d
		for i in infos.size():
			var d: Dictionary = infos[i]
			x += d.crown_radius
			xs.append(x)
			_place(d.mesh, Vector3(x, 0, 0))
			x += d.crown_radius + 1.0
			print("%s %s: %.1f m tall, %d internodes, %d tris, %.0f ms" % [NAMES[p], ("class %s" % rows[i]) if decays else ("forest" if rows[i] else "open"), d.height, d.internodes, d.tris, d.ms])
		x += 2.0
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(600, 600)
	ground.mesh = pm
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.2, 0.19, 0.13)
	gm.roughness = 0.95
	ground.material_override = gm
	# --set=ground_slope:R: the ground falls toward +Z at that slope, as the trees on a bank are
	# built (trees.md 5q).
	if overrides.has("ground_slope"):
		ground.rotation.x = float(overrides["ground_slope"])
	# --set=cliff_angle:R: the ground is the face a cliff tree grows from (trees.md 5bg), falling toward +Z.
	if overrides.has("cliff_angle"):
		ground.rotation.x = float(overrides["cliff_angle"])
	add_child(ground)
	if litter and xs.size() > 0:
		_add_litter(Vector3(xs[0], 0, 0))
	var sky := ProceduralSkyMaterial.new()
	var sk := Sky.new()
	sk.sky_material = sky
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sk
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.pathtracing_enabled = not raster
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_max_bounces = 3
	# Raster: screen-space occlusion, as games draw it (the path tracer finds it by itself).
	# Without it dense foliage and flower clusters were flat-lit to their core and the
	# raster/path-traced pair differed more than lighting should.
	if raster and not OS.has_environment("NO_SSAO"):
		env.ssao_enabled = true
	# Needles are a few millimetres wide, far under a pixel at lineup distance: without
	# multisampling most miss every sample point and conifers read as bare sticks. Games run TAA
	# or DLSS, which integrate that coverage; 8x MSAA stands in for it here.
	get_viewport().msaa_3d = Viewport.MSAA_8X
	if OS.has_environment("LOD0"):
		get_viewport().mesh_lod_threshold = 0.0
	if OS.has_environment("GLAZE_HOURS"):
		_ice_storm(float(OS.get_environment("GLAZE_HOURS")))
	if OS.has_environment("FIRE_AGE"):
		_past_fire(float(OS.get_environment("FIRE_AGE")), float(OS.get_environment("SCORCH")) if OS.has_environment("SCORCH") else 30.0)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(sun_dir.x, sun_dir.y, 0)
	sun.light_energy = sun_energy
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 300.0
	if pollards:
		# Four splits over 30 m and a large atlas: over 40 m the bole's leaf-free branch shadows
		# came out in square steps.
		sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
		sun.directional_shadow_max_distance = 30.0
		RenderingServer.directional_shadow_atlas_set_size(8192, true)
	elif view in ["bole", "junction", "fork", "leaf", "veteran", "base"]:
		# Close-ups: the cascades over 300 m blur the leaves' shadow flecks into blocky speckle.
		sun.directional_shadow_max_distance = 40.0
	if OS.has_environment("SHADOW_MAX"):
		# env SHADOW_MAX=m: the sun's shadow distance (cascade reach) for this shot.
		sun.directional_shadow_max_distance = float(OS.get_environment("SHADOW_MAX"))
	add_child(sun)
	var vet_az := 0.0
	if view == "veteran":
		# The lower 4 m of the first tree's bole, facing its basal hollow (else its largest
		# feature), lit side-on by a low sun from the camera's side so hollows and burls model.
		var best_k := 99
		for f in first_info.features:
			if int(f.kind) != 2 and int(f.kind) < best_k:
				best_k = int(f.kind)
				vet_az = float(f.azimuth)
		if OS.has_environment("VAZ"):
			vet_az = float(OS.get_environment("VAZ"))
		print("veteran view azimuth %.4f" % vet_az)
		for f in first_info.features:
			print("feature ", f)
		var la := vet_az + deg_to_rad(55.0)
		var target := Vector3(xs[0], 1.4, 0)
		var ldir := Vector3(cos(la) * cos(deg_to_rad(18.0)), sin(deg_to_rad(18.0)), sin(la) * cos(deg_to_rad(18.0)))
		sun.look_at_from_position(target + ldir * 10.0, target)
		sun.directional_shadow_max_distance = 40.0
	var cam := Camera3D.new()
	cam.fov = 40.0
	add_child(cam)
	var cx := x * 0.5
	if pollards:
		cam.position = Vector3(5.0, 1.7, 11.0)
		cam.look_at(Vector3(5.0, 1.5, 0))
		cam.fov = 42.0
		if OS.has_environment("POLLARD"):
			# One tree whole, filling the frame's height: env POLLARD=0 willow, 1 beech, 2 hazel.
			var i := int(OS.get_environment("POLLARD"))
			var at := Vector3(xs[i] - (0.8 if i == 2 else 0.0), 0, 3.0 if i == 2 else 0.0)
			var h: float = pollard_heights[i] * 1.06
			cam.fov = 40.0
			var d := maxf(4.0, h * 0.5 / tan(deg_to_rad(cam.fov * 0.5)))
			cam.position = at + Vector3(0, h * 0.47, d * 1.18)
			cam.look_at(at + Vector3(0, h * 0.47, 0))
		if OS.has_environment("CAM"):
			var cv := OS.get_environment("CAM").split_floats(",")
			cam.position = Vector3(cv[0], cv[1], cv[2])
			cam.look_at(Vector3(cv[3], cv[4], cv[5]))
			cam.fov = cv[6]
	elif view == "trunk":
		# Bark at arm's length: 2.2 m from the first tree's trunk, at chest height.
		cam.position = Vector3(xs[0] + 0.3, 1.4, 2.2)
		cam.look_at(Vector3(xs[0], 1.2, 0))
		cam.fov = 40.0
	elif view == "base":
		# The foot of the first tree, where moss gathers: 3 m away, looking down at the flare.
		cam.position = Vector3(xs[0] + 0.6, 1.1, 3.0)
		cam.look_at(Vector3(xs[0], 0.45, 0))
		cam.fov = 45.0
		if OS.has_environment("CAM"): # As on the bole view: "dx,y,z,lx,ly,lz,fov" from the tree.
			var cv := OS.get_environment("CAM").split_floats(",")
			cam.position = Vector3(xs[0] + cv[0], cv[1], cv[2])
			cam.look_at(Vector3(xs[0] + cv[3], cv[4], cv[5]))
			cam.fov = cv[6]
	elif view == "veteran":
		var out := Vector3(cos(vet_az), 0, sin(vet_az))
		var cy := float(OS.get_environment("VCAMY")) if OS.has_environment("VCAMY") else 1.5
		cam.position = Vector3(xs[0], cy, 0) + out * 4.6
		cam.look_at(Vector3(xs[0], 1.6 if cy > 1.0 else 0.4, 0))
		cam.fov = 50.0
	elif view == "fungi":
		# Close on the first tree's fungus cluster number FUNGI (env, default 0): from 0.7 m out
		# along the wood's normal, a little above and to the side.
		var fp: PackedFloat32Array = first_info.mesh.get_meta("tree_fungi", PackedFloat32Array())
		var k := int(OS.get_environment("FUNGI")) if OS.has_environment("FUNGI") else 0
		var dist := float(OS.get_environment("FDIST")) if OS.has_environment("FDIST") else 0.7
		if OS.has_environment("FALL") and fp.size() >= 8:
			# All clusters: from DIST out along their mean normal at knee-to-hip height (0.6 m),
			# looking at their centroid, a little along the log.
			var c := Vector3.ZERO
			var nn := Vector3.ZERO
			var kinds := []
			for j in fp.size() / 8:
				c += Vector3(fp[j * 8], fp[j * 8 + 1], fp[j * 8 + 2])
				nn += Vector3(fp[j * 8 + 3], 0, fp[j * 8 + 5])
				kinds.append(int(fp[j * 8 + 7]))
			c = c / (fp.size() / 8) + Vector3(xs[0], 0, 0)
			var fl := nn.normalized() if nn.length() > 0.01 else Vector3(0, 0, 1)
			var along := fl.cross(Vector3.UP).normalized()
			cam.position = c + fl * dist + along * float(OS.get_environment("FALONG") if OS.has_environment("FALONG") else "0.6")
			cam.position.y = 0.6
			cam.look_at(c)
			print("fungi kinds ", kinds, " pts ", fp)
			cam.fov = 55.0
		elif fp.size() >= (k + 1) * 8:
			var at := Vector3(fp[k * 8], fp[k * 8 + 1], fp[k * 8 + 2]) + Vector3(xs[0], 0, 0)
			var nrm := Vector3(fp[k * 8 + 3], fp[k * 8 + 4], fp[k * 8 + 5])
			var flat := Vector3(nrm.x, 0, nrm.z).normalized() if Vector2(nrm.x, nrm.z).length() > 0.2 else Vector3(0, 0, 1)
			cam.position = at + flat * dist + Vector3(0, 0.25 * dist, 0) + flat.cross(Vector3.UP) * 0.3 * dist
			cam.look_at(at + Vector3(0, 0.04, 0))
			print("fungi clusters ", fp.size() / 8, " kind ", fp[k * 8 + 7])
			cam.fov = 40.0
	elif view == "lichen":
		# Close on the first tree's lichen strands (trees.md 5h): the fungi surface's vertex
		# number LV (env, default the middle one), from LDIST (default 0.35 m) to its south-east.
		var lm: Mesh = first_info.mesh
		var at := Vector3(xs[0], 3, 0)
		for si in lm.get_surface_count():
			if lm.surface_get_name(si) == (OS.get_environment("LSURF") if OS.has_environment("LSURF") else "fungi"):
				var vv: PackedVector3Array = lm.surface_get_arrays(si)[Mesh.ARRAY_VERTEX]
				var li := int(OS.get_environment("LV")) if OS.has_environment("LV") else vv.size() / 2
				if li < 0:
					li += vv.size() # Negative: counted from the end (the last part built).
				at = vv[clampi(li, 0, vv.size() - 1)] + Vector3(xs[0], 0, 0)
				print("lichen surface vertices ", vv.size(), " at ", at - Vector3(xs[0], 0, 0))
		var ld := float(OS.get_environment("LDIST")) if OS.has_environment("LDIST") else 0.35
		# env LDIR=x,y,z: the direction from the vertex to the camera (default south-east, a
		# little above; a negative y looks up into the crown with sky behind).
		var ldir := Vector3(0.6, 0.25, 0.75)
		if OS.has_environment("LDIR"):
			if OS.get_environment("LDIR").begins_with("out"):
				# LDIR=out[,up]: outside the crown, straight out from the stem and from below
				# (up, default -0.6), so the part stands against the sky, not the crown.
				var rad := at - Vector3(xs[0], at.y, 0)
				var up := OS.get_environment("LDIR").split_floats(",")
				ldir = rad.normalized() + Vector3(0, up[1] if up.size() > 1 else -0.6, 0)
			else:
				var lv := OS.get_environment("LDIR").split_floats(",")
				ldir = Vector3(lv[0], lv[1], lv[2])
		cam.position = at + ldir.normalized() * ld
		cam.look_at(at)
		cam.fov = 40.0
		# env LNEAR=m: clip what lies closer than that (leaves brushing the lens).
		if OS.has_environment("LNEAR"):
			cam.near = float(OS.get_environment("LNEAR"))
	elif view == "log":
		# The last plant in the row (the log with --decays) from 3.5 m, slightly above.
		cam.position = Vector3(xs[xs.size() - 1] + 1.0, 1.6, 3.5)
		cam.look_at(Vector3(xs[xs.size() - 1], 0.3, 0))
		cam.fov = 50.0
		# env LOGCAM="t,dist,height,side,fov": framed on the log itself, at fraction t from its
		# base along its axis (tree_deadwood_axis), dist metres off to one side (side +1/-1) and
		# height above the ground, looking at the log's top there.
		var lm: Mesh = null
		for c in get_children():
			if c is MeshInstance3D and (c as MeshInstance3D).mesh != null and (c as MeshInstance3D).mesh.has_meta("tree_deadwood_axis"):
				lm = (c as MeshInstance3D).mesh
				if OS.has_environment("LOGCAM"):
					var lc := OS.get_environment("LOGCAM").split_floats(",")
					var ax: PackedFloat32Array = lm.get_meta("tree_deadwood_axis")
					var o: Vector3 = (c as Node3D).global_position
					var pa := o + Vector3(ax[0], ax[1], ax[2])
					var pb := o + Vector3(ax[3], ax[4], ax[5])
					var at := pa.lerp(pb, lc[0])
					var dir := (pb - pa).normalized()
					var side := Vector3(-dir.z, 0, dir.x).normalized() * lc[3]
					var tgt := at + Vector3(0, ax[6] * 0.5, 0)
					cam.position = at + side * lc[1] + Vector3(0, lc[2], 0)
					cam.look_at(tgt)
					cam.fov = lc[4]
		if OS.has_environment("CAM"): # "dx,y,z,lx,ly,lz,fov" from the log's x.
			var cv := OS.get_environment("CAM").split_floats(",")
			cam.position = Vector3(xs[xs.size() - 1] + cv[0], cv[1], cv[2])
			cam.look_at(Vector3(xs[xs.size() - 1] + cv[3], cv[4], cv[5]))
			cam.fov = cv[6]
	elif view == "fork":
		# Where the first limbs leave the stem: the junctions (trees.md 2d).
		var cb: float = first_info.crown_base
		cam.position = Vector3(xs[0] + 2.2, cb + 0.6, 2.6)
		cam.look_at(Vector3(xs[0], cb + 0.4, 0))
		cam.fov = 40.0
	elif view == "bole":
		# Standing 4.5 m from the first tree, eye at 1.3 m, looking at where the low limbs leave.
		cam.position = Vector3(xs[0] + 0.8, 1.3, 4.5)
		cam.look_at(Vector3(xs[0], 1.9, 0))
		cam.fov = 60.0
		if OS.has_environment("CAM"):
			var cv := OS.get_environment("CAM").split_floats(",")
			cam.position = Vector3(xs[0] + cv[0], cv[1], cv[2])
			cam.look_at(Vector3(xs[0] + cv[3], cv[4], cv[5]))
			cam.fov = cv[6]
	elif view == "junction":
		# Close on where a low limb leaves the first tree's trunk (trees.md 2d): the lowest limb
		# of 4 cm or more, seen from its side at 2 m, a little below.
		var caps: PackedFloat32Array = first_info.capsules
		var best := -1
		for c in range(0, caps.size(), 8):
			var a := Vector3(caps[c], caps[c + 1], caps[c + 2])
			var b := Vector3(caps[c + 3], caps[c + 4], caps[c + 5])
			var dir := (b - a).normalized()
			# A limb's first capsule starts on its parent's axis, off the trunk's foot. It must be
			# a true limb (under half the trunk's girth: thicker is a fork, which gets no weld),
			# spreading rather than steep or hanging.
			if caps[c + 6] < 0.04 or dir.y > 0.7 or dir.y < 0.0 or a.y < 0.8:
				continue
			var trunk_r := 0.0
			for t in range(0, caps.size(), 8):
				var ta := Vector3(caps[t], caps[t + 1], caps[t + 2])
				var tb := Vector3(caps[t + 3], caps[t + 4], caps[t + 5])
				if Vector2(ta.x, ta.z).length() < 0.4 and ta.y <= a.y and tb.y >= a.y and (tb - ta).normalized().y > 0.85:
					trunk_r = max(trunk_r, caps[t + 6])
			if trunk_r <= 0.0 or caps[c + 6] > 0.5 * trunk_r or Vector2(a.x, a.z).length() > trunk_r:
				continue
			if best < 0 or a.y < caps[best + 1]:
				best = c
		if best >= 0:
			var a := Vector3(caps[best], caps[best + 1], caps[best + 2])
			var b := Vector3(caps[best + 3], caps[best + 4], caps[best + 5])
			var hd := Vector3(b.x - a.x, 0, b.z - a.z).normalized()
			var side := hd.cross(Vector3.UP)
			if junction_side < 0:
				side = -side
			var target := Vector3(xs[0], 0, 0) + a + hd * caps[best + 6] * 2.0
			cam.position = target + side * 2.0 - hd * 0.6 + Vector3(0, -0.3, 0)
			cam.look_at(target)
		cam.fov = 40.0
	elif view == "crop" or view == "leaf":
		var h: float = first_info.height
		var cr: float = first_info.crown_radius
		if OS.has_environment("CROP_HR"): # "height,crown radius": the same framing for a pair whose trees differ a little.
			var hr := OS.get_environment("CROP_HR").split_floats(",")
			h = hr[0]
			cr = hr[1]
		print("crop framing CROP_HR=%f,%f" % [h, cr])
		cam.position = Vector3(xs[0] + cr * 0.9, h * 0.62, 4.0)
		cam.look_at(Vector3(xs[0], h * 0.62, 0))
		cam.fov = 30.0 if view == "crop" else 7.0
		if OS.has_environment("CAM"): # "dx,y,z,lx,ly,lz,fov" from the first tree's stem: e.g. up into the crown against the sky.
			var cv := OS.get_environment("CAM").split_floats(",")
			cam.position = Vector3(xs[0] + cv[0], cv[1], cv[2])
			cam.look_at(Vector3(xs[0] + cv[3], cv[4], cv[5]))
			cam.fov = cv[6]
	else:
		var span: float = max(x, tallest * 1.6)
		var dist := span * 0.5 / tan(deg_to_rad(cam.fov * 0.5)) * 0.62 + 6.0
		cam.position = Vector3(cx, tallest * 0.45, dist)
		cam.look_at(Vector3(cx, tallest * 0.42, -6))
		if OS.has_environment("CAM"): # "dx,y,z,lx,ly,lz,fov" from the row's centre.
			var cv := OS.get_environment("CAM").split_floats(",")
			cam.position = Vector3(cx + cv[0], cv[1], cv[2])
			cam.look_at(Vector3(cx + cv[3], cv[4], cv[5]))
			cam.fov = cv[6]

# A past fire under the whole bench (env FIRE_AGE years ago, SCORCH metres of crown scorch): the fire globals a
# PhysXFireSpread3D publishes (vegetation_fire.h), set by hand, no flame now. Foliage below the scorch height is
# killed brown and, with time, cast (trees.md 5af).
# An ice storm (trees.md 5be): a weather map with a warm layer aloft (+4 C) over -3 C air rains 2.5 mm/h for p_hours, then
# clears; the glaze stays on everything (env GLAZE_HOURS=H).
func _ice_storm(p_hours: float) -> void:
	var wm := WeatherMap3D.new()
	add_child(wm)
	wm.set_temperature(-3.0)
	wm.set_rain_rate(2.5)
	wm.warm_nose_temperature = 4.0
	for h in int(ceil(p_hours)):
		wm.advance(3600.0)
	wm.set_rain_rate(0.0)
	wm.advance(1800.0)
	print("ice storm: %.1f mm of glaze after %.0f h" % [wm.get_glaze_at(Vector3()), p_hours])


func _past_fire(p_years: float, p_scorch: float) -> void:
	var state := Image.create_empty(1, 1, false, Image.FORMAT_RGBA8)
	state.set_pixel(0, 0, Color(1.0, 0.0, 0.0, sqrt(minf(p_scorch / 48.0, 1.0))))
	var age := Image.create_empty(1, 1, false, Image.FORMAT_R8)
	age.set_pixel(0, 0, Color(maxf(clampf(p_years / 2.0, 0.0, 1.0), 1.0 / 255.0), 0, 0))
	RenderingServer.global_shader_parameter_set("fire_state_map", ImageTexture.create_from_image(state))
	RenderingServer.global_shader_parameter_set("fire_age_map", ImageTexture.create_from_image(age))
	RenderingServer.global_shader_parameter_set("fire_char_rect", Color(-200, -200, 400, 400))
	WorldContracts.publish_fire_shading() # The leaves carry their fire code only once a fire publishes its maps.

func _render_later() -> void:
	if OS.has_environment("WIRE"):
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_WIREFRAME
	var frames := 8 if raster else 12
	if not raster:
		# The path tracer captures and builds wind-animated surfaces under a per-frame budget:
		# wait until none is pending before the counted frames, or the shot can miss geometry.
		for i in 600:
			await RenderingServer.frame_post_draw
			if get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES) == 0:
				break
	var t0 := 0
	for i in frames:
		if i == frames - 4:
			t0 = Time.get_ticks_usec()
		await RenderingServer.frame_post_draw
	# The last four frames' mean, after shaders and acceleration structures settled.
	print("frame %.1f ms" % ((Time.get_ticks_usec() - t0) / 4000.0))
	get_viewport().get_texture().get_image().save_png(out)
	print("saved ", out)
	get_tree().quit(1 if fails > 0 else 0)


# --thin-states: [name, leaves are thin casters, share of the shadow rays that filter through them, samples].
const THIN_SETTLE := 60 # Frames Ray Reconstruction gets before a still, and frames a pan takes.
const THIN_STATES := [["warm_full", false, 0.25, 1], ["warm_thin", true, 0.1, 1],
		["reference", false, 1.0, 8], ["full_25", false, 0.25, 1], ["thin_25", true, 0.25, 1], ["full_10", false, 0.1, 1], ["thin_10", true, 0.1, 1]]

func _render_thin_states() -> void:
	const SHARE := "rendering/pathtracing/thin_shadow_ray_share"
	var env: Environment = get_viewport().world_3d.environment
	get_viewport().msaa_3d = Viewport.MSAA_DISABLED
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
	get_viewport().scaling_3d_scale = dlss
	var shaders := {} # Leaf shader -> its code.
	for mi: MeshInstance3D in find_children("*", "MeshInstance3D", true, false):
		_thin_shaders_of(mi.mesh, shaders)
	print("THIN_STATES %d thin leaf shaders" % shaders.size())
	if shaders.is_empty():
		push_error("--thin-states: no leaf of these trees is a thin caster; nothing to compare")
	var cam := get_viewport().get_camera_3d()
	var home := cam.position
	for state: Array in THIN_STATES:
		for sh: Shader in shaders:
			var code: String = shaders[sh] if state[1] else shaders[sh].replace("rt_thin_caster, ", "")
			if sh.code != code:
				sh.code = code
		ProjectSettings.set_setting(SHARE, state[2])
		env.pathtracing_samples_per_pixel = state[3]
		for i in 600:
			await RenderingServer.frame_post_draw
			if i >= 3 and get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES) == 0:
				break
		for i in THIN_SETTLE:
			await RenderingServer.frame_post_draw
		if state[0].begins_with("warm"):
			continue
		var at := "%s_%s" % [out.get_basename(), state[0]]
		for i in 8:
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png("%s_f%d.png" % [at, i])
		# A pan to the same place: 1 cm a frame.
		for i in THIN_SETTLE:
			cam.position = home - cam.basis.x * 0.01 * (THIN_SETTLE - 1 - i)
			await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("%s_pan.png" % at)
		cam.position = home
		print("THIN_STATE %s thin %s share %.2f samples %d saved %s_*.png" % [state[0], state[1], state[2], state[3], at])
	get_tree().quit()


func _thin_shaders_of(p_mesh: Mesh, r_shaders: Dictionary) -> void:
	if p_mesh == null:
		return
	for i in p_mesh.get_surface_count():
		var mat := p_mesh.surface_get_material(i) as ShaderMaterial
		if mat != null and mat.shader != null and mat.shader.code.contains("rt_thin_caster, "):
			r_shaders[mat.shader] = mat.shader.code
	if p_mesh is ArrayMesh:
		for mm: MultiMesh in p_mesh.get_parts():
			_thin_shaders_of(mm.mesh, r_shaders)


# Winter pasture under the pollards: GrassField3D grazed short, its blades upright (leaning tiles
# band under a low sun), on its own ground shader so gaps show the sward's base, not a bare plane.
func _add_winter_grass() -> void:
	var g := GrassField3D.new()
	g.blade_height = Vector2(0.05, 0.16)
	g.blade_width = 0.03
	g.density = 220.0
	g.lean = 0.12
	g.dryness = 0.75
	g.radius = 40.0
	add_child(g)
	var gs := Shader.new()
	gs.code = "shader_type spatial;\n" + GrassField3D.get_ground_shader_code() + """
varying vec3 wp;
void vertex() { wp = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; }
void fragment() {
	ALBEDO = grass_ground(wp, vec3(0.11, 0.1, 0.06));
	ROUGHNESS = 0.95;
}
"""
	var gm := ShaderMaterial.new()
	gm.shader = gs
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(200, 200)
	ground.mesh = pm
	ground.material_override = gm
	ground.position.y = 0.002
	add_child(ground)

# Leaf litter round a tree's foot: fallen oak leaves (about 8 x 5 cm, curled, browns from fresh
# to rotted), lying near flat, dense enough that the roots sink into a covered floor rather than
# a bare plane. Leaves within the stem are left out; the roots cover the rest.
func _add_litter(p_at: Vector3) -> void:
	var sh := Shader.new()
	sh.code = """shader_type spatial;
render_mode cull_disabled;
varying vec3 col;
void vertex() { col = COLOR.rgb; }
void fragment() {
	vec2 q = UV * 2.0 - 1.0;
	// A lobed oak leaf outline: an ellipse with wavy margins and a stalk.
	float a = atan(q.y, q.x);
	float r = length(q * vec2(1.0, 1.6));
	float lobes = 0.88 + 0.12 * cos(a * 7.0);
	if (r > lobes) discard;
	float vein = smoothstep(0.03, 0.0, abs(q.y)) * 0.25;
	ALBEDO = col * (1.0 - vein) * (0.85 + 0.15 * r);
	ROUGHNESS = 0.8;
}"""
	var mat := ShaderMaterial.new()
	mat.shader = sh
	var qm := QuadMesh.new()
	qm.size = Vector2(0.09, 0.09)
	qm.orientation = PlaneMesh.FACE_Y
	qm.material = mat
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = true
	mm.mesh = qm
	var rng := RandomNumberGenerator.new()
	rng.seed = 4242
	var n := 60000
	mm.instance_count = n
	var browns := [Color(0.32, 0.2, 0.09), Color(0.22, 0.14, 0.07), Color(0.4, 0.28, 0.13), Color(0.16, 0.11, 0.06), Color(0.3, 0.24, 0.12)]
	for i in n:
		var rr := sqrt(rng.randf()) * 7.0 + 0.25
		var ang := rng.randf() * TAU
		var pos := p_at + Vector3(cos(ang) * rr, 0.003 + 0.02 * rng.randf(), sin(ang) * rr)
		var b := Basis(Vector3.UP, rng.randf() * TAU)
		b = b * Basis(Vector3.RIGHT, rng.randf_range(-0.35, 0.35)) * Basis(Vector3.FORWARD, rng.randf_range(-0.25, 0.25))
		var sc := rng.randf_range(0.7, 1.2)
		b = b.scaled(Vector3(sc, sc, sc))
		mm.set_instance_transform(i, Transform3D(b, pos))
		var c: Color = browns[rng.randi() % browns.size()]
		# The leaf colours are sRGB; the shader's albedo is linear.
		mm.set_instance_color(i, c.lerp(Color(0.12, 0.1, 0.06), rng.randf() * 0.4).srgb_to_linear())
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = mm
	add_child(mi)
