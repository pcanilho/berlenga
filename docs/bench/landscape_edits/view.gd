# Stills of a crater on a Landscape3D (terrain material with its virtual texture, or --plain), before and after the
# edit, raster or path traced: the drawn mesh (a new BLAS under the path tracer) and the VT pages follow the edit.
# Prints the VT pages baked over 120 frames with nothing changing and over the 120 after the edit (--edit-off=150 puts
# the crater off the view's own pages: only the pages over it rebake).
# xvfb-run -a godot --path docs/bench/landscape_edits --rendering-driver vulkan --script view.gd -- --out=DIR
#     [--raster | --both] [--snow=MM] [--rime=MM] [--salt=0..1] [--spp=4] [--radius=5] [--plain] [--uplift=0.3] [--up=2.5 --back=3] [--lset=prop:value,...] [--mset=prop:value,...] [--edit-off=DX] [--scans=DIR] [--sea=y] [--only-after] [--vt-frames=300] [--exposure=1] [--grass] [--patch] [--scale=0.75] [--mirror] [--sun=X:Y:Z] [--time=20] [--sun-turn=6 --sun-step=0.2] [--move=8] [--leave] [--split-view] [--ab=shading/region_gates,...] [--vt-truth]
#     [--ab-turns=4 --ab-settle=24 --ab-time=10]
# (size: the engine's --resolution 960x540 before --script)
extends SceneTree

var args := {}
var stand_ins: Array[ImageTexture] = [] # --rime, --salt
var land: Landscape3D
var raster := false
var grasses: Array[GrassField3D] = []


func _pt_ready() -> bool:
	var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	return (int(RenderingServer.get_rendering_not_ready_reasons()) & mask) == 0


# Frames until the view settled: the VT has no page wanted, the path tracer nothing pending (twelve frames
# first: nothing is pending either before the ground's meshes come in), then a few more so the samples converge.
func _settle(what: String) -> void:
	var start := Time.get_ticks_msec()
	var n := 0
	var vt: TerrainVirtualTexture = null
	var baked := 0
	while Time.get_ticks_msec() - start < 900000:
		land.update_lods_from_camera()
		await RenderingServer.frame_post_draw
		n += 1
		vt = land.get_virtual_texture()
		if vt:
			baked += vt.get_baked_last_frame()
		# The VT keeps asking for pages while its feedback moves; past --vt-frames it counts as settled.
		# Reads off (rendering/terrain/virtual_texture/reads): nothing bakes, so it never gets ready.
		var vt_done: bool = vt == null or not ProjectSettings.get_setting_with_override("rendering/terrain/virtual_texture/reads") or (vt.is_ready() and (vt.get_wanted_count() == 0 or n >= int(args.get("vt-frames", "300"))))
		# Every blade tile built (they come in a few a frame, those an edit cleared too).
		var grown := grasses.all(func(g: GrassField3D) -> bool: return g.is_still_frozen())
		if n >= (4 if raster else 12) and vt_done and grown and (raster or _pt_ready()):
			break
	for i in int(args.get("frames", "2" if raster else "6")):
		await RenderingServer.frame_post_draw
		vt = land.get_virtual_texture()
		if vt:
			baked += vt.get_baked_last_frame()
	# The ground page cache: the share of the pixels asking for a page that found it held, and the pages asked for.
	var share := vt.get_feedback_held_share() if vt else -1.0
	if share >= 0.0:
		print("%s: PAGE_CACHE hit=%.1f%% asked=%d held=%d size=%d" % [what, share * 100.0, vt.get_feedback_count(), vt.get_resident_count(), vt.get_capacity()])
	# The ground's pixels by what they need of the full shader (raster, the last readback): nothing, a page on its way, the blend.
	var need: Vector3i = land.get_stats().get("page_reports", Vector3i())
	var all := need.x + need.y + need.z
	if raster and all > 0:
		print("%s: PAGE_NEED served=%.2f%% missing=%.2f%% blend=%.2f%% of %d reports; draws page=%d split=%d" % [what, need.x * 100.0 / all, need.y * 100.0 / all, need.z * 100.0 / all, all, land.get_stats()["page_shader_draws"], land.get_stats()["page_split_draws"]])
	print("%s: settled after %d frames, %.1f s; VT %s, %d pages baked" % [what, n, (Time.get_ticks_msec() - start) / 1000.0, "on" if vt else "OFF", baked])


func _initialize() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	# --both: the raster still, then path tracing switched on in the same settled scene for its own.
	raster = args.has("raster") or args.has("both")
	get_root().scaling_3d_scale = float(args.get("scale", "1"))
	var world := Node3D.new()
	get_root().add_child(world)
	await process_frame
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false
	gen.glacial_enabled = false
	gen.glacial_converged = false
	gen.tile_erosion_enabled = false
	gen.strata_enabled = false
	gen.dunes_enabled = false
	gen.deposition = 0.0
	gen.moraine_age = 0.0
	gen.scree_age = 0.0
	gen.meander_age = 0.0
	gen.outwash_age = 0.0
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = float(args.get("uplift", "0.3")) # rolling ground, where a crater reads
	world.add_child(gen)
	gen.generate()

	var env := Environment.new()
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.pathtracing_sky_shader_enabled = true
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.tonemap_exposure = float(args.get("exposure", "1"))
	env.pathtracing_enabled = not raster
	env.ssr_enabled = args.has("ssr") # reads the same normals, and the roughness
	env.ssao_enabled = args.has("ssao") # the depth pass then writes normals
	env.pathtracing_samples_per_pixel = int(args.get("spp", "4"))
	env.pathtracing_max_bounces = 2
	var we := WorldEnvironment.new()
	we.environment = env
	world.add_child(we)
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 300.0
	world.add_child(sun)

	land = Landscape3D.new()
	land.spacing = 1.0
	if args.has("lset"):
		for kv in args["lset"].split(","):
			var pv: PackedStringArray = kv.split(":")
			land.set(pv[0], float(pv[1]))
	if args.has("plain"):
		var sm := StandardMaterial3D.new()
		sm.albedo_color = Color(0.35, 0.3, 0.22)
		land.material = sm
	else:
		var tm := TerrainMaterial3D.new()
		tm.use_generator(gen)
		tm.sea_level = float(args.get("sea", str(tm.sea_level))) # --sea=y: far below the ground, no beach sand
		# --scans=DIR: a folder of ground scans (scans.cfg, as docs/bench/landscape/fetch_art.sh leaves in art/terrain_layers).
		if args.has("scans"):
			tm.update_shader()
			print("ground scans: %d layers" % tm.load_scan_set(args["scans"]))
			tm.update_shader()
		# --mset=prop:value,...: the material's properties, as --lset is the landscape's.
		if args.has("mset"):
			for kv in args["mset"].split(","):
				var pv: PackedStringArray = kv.split(":")
				tm.set(pv[0], float(pv[1]))
		land.material = tm
	world.add_child(land)
	land.source = land.get_path_to(gen)
	land.rebuild()
	land.load_all_heights()

	# Looking down into the crater from its rim, the sun low across it so the bowl and lip shade.
	# The flattest spot within 150 m of the centre (a crater on open ground), unless given.
	var at := Vector3(float(args.get("x", "0")), 0.0, float(args.get("z", "0")))
	if not args.has("x"):
		var best := INF
		for z in range(-150, 151, 10):
			for x in range(-150, 151, 10):
				var q := Vector3(x, 0, z)
				var sl := absf(land.get_height(q + Vector3(12, 0, 0)) - land.get_height(q - Vector3(12, 0, 0))) + absf(land.get_height(q + Vector3(0, 0, 12)) - land.get_height(q - Vector3(0, 0, 12)))
				if sl < best:
					best = sl
					at = q
	at.y = land.get_height(at)
	var r := float(args.get("radius", "5"))
	var cam := Camera3D.new()
	cam.fov = 50.0
	cam.near = 0.05
	world.add_child(cam)
	var eye := at + Vector3(0, 0, r * float(args.get("back", "3.2")))
	eye.y = maxf(land.get_height(eye), at.y) + r * float(args.get("up", "2.0"))
	cam.look_at_from_position(eye, at - Vector3(0, r * 0.3, 0))
	cam.make_current()
	print("camera at %s looking at %s (ground %.1f under it)" % [cam.global_position, at, land.get_height(cam.global_position)])
	land.camera = land.get_path_to(cam)
	# --sun=X:Y:Z: where the sun stands, from the view's centre.
	var sf: PackedStringArray = args.get("sun", "-300:300:-120").split(":")
	sun.look_at_from_position(at + Vector3(float(sf[0]), float(sf[1]), float(sf[2])), at)

	# --snow=MM: a snow cover over the ground (MM of water, new snow at 100 kg/m3) before the crater.
	if args.has("snow"):
		var snow := SnowCover3D.new()
		snow.extent = 128.0
		snow.resolution = int(args.get("snow-res", "256"))
		world.add_child(snow)
		snow.follow_target = snow.get_path_to(cam)
		snow.height_source = snow.get_path_to(land)
		await process_frame
		snow.add_snow(float(args["snow"]), 100.0, false)
	# --rime=MM and --salt=0..1: stand-ins for WeatherMap3D's rime (left of the centre, grown toward the centre and the
	# camera) and sea salt (right of it), each easing in from 1 to 4 m out, so one still holds both, their edges and bare ground.
	if args.has("rime") or args.has("salt"):
		var side := 64.0
		var rime_map := Image.create(256, 256, false, Image.FORMAT_RGBAF)
		var salt_map := Image.create(256, 256, false, Image.FORMAT_RGBAF)
		var into := Vector2(1.0, 1.0).normalized() * float(args.get("rime", "0"))
		for px in 256:
			var off := (px + 0.5) / 256.0 * side - side * 0.5
			var r_mm := into * smoothstep(-1.0, -4.0, off)
			rime_map.fill_rect(Rect2i(px, 0, 1, 256), Color(0.0, 0.0, r_mm.x, r_mm.y))
			salt_map.fill_rect(Rect2i(px, 0, 1, 256), Color(0.0, float(args.get("salt", "0")) * smoothstep(1.0, 4.0, off), 0.0, 1.0))
		var dry := Image.create(4, 4, false, Image.FORMAT_RGBAF)
		var over := Vector4(at.x - side * 0.5, at.z - side * 0.5, side, side)
		stand_ins = [ImageTexture.create_from_image(rime_map), ImageTexture.create_from_image(salt_map), ImageTexture.create_from_image(dry)]
		RenderingServer.global_shader_parameter_set("weather_frost_map", stand_ins[0].get_rid())
		RenderingServer.global_shader_parameter_set("weather_spray_map", stand_ins[1].get_rid())
		RenderingServer.global_shader_parameter_set("weather_state_map", stand_ins[2].get_rid())
		RenderingServer.global_shader_parameter_set("weather_map_rect", over)
		RenderingServer.global_shader_parameter_set("weather_spray_rect", over)
	# --mirror: a mirror before the camera, showing the ground behind it (the path tracer's page requests).
	if args.has("mirror"):
		var glass := MeshInstance3D.new()
		var quad := QuadMesh.new()
		quad.size = Vector2(6, 3)
		glass.mesh = quad
		var mm := StandardMaterial3D.new()
		mm.metallic = 1.0
		mm.roughness = 0.0
		mm.albedo_color = Color.WHITE
		glass.material_override = mm
		world.add_child(glass)
		glass.global_transform = cam.global_transform * Transform3D(Basis(Vector3.RIGHT, deg_to_rad(12.0)), Vector3(0, 0, -4))
	# --grass: a short sward round the crater (it clears the ground the edit moves), a tall layer over a dense one.
	if args.has("grass"):
		# The ground's height under the blades: without it they all stand at one height, buried where the ground rises.
		var ground := TerrainDataMap3D.new()
		ground.size = 256.0
		ground.resolution = 512
		ground.bake_on_ready = false
		world.add_child(ground)
		ground.global_position = Vector3(at.x, 0, at.z)
		ground.height_source = ground.get_path_to(land)
		ground.bake()
		for layer in [[Vector2(0.12, 0.3), 260.0, 40.0], [Vector2(0.05, 0.14), 900.0, 24.0]]:
			var grass := GrassField3D.new()
			grass.blade_height = layer[0]
			grass.density = layer[1]
			grass.radius = layer[2]
			grass.still_shot = true
			world.add_child(grass)
			grass.data_map = grass.get_path_to(ground)
			grasses.push_back(grass)
			await process_frame
	# --patch: the ground a character stands on (GroundSurface3D, 32 m round the camera), a dozen footprints ahead of it.
	# --patch=coarse: with a sixteenth of its triangles, for a software driver (one thread runs its vertices).
	# --patch=near: half as wide with its fine part 4 m instead of 8, 3 m ahead of the camera, prints 25 cm apart.
	var prints: GroundSurface3D
	if args.has("patch"):
		var walker := Node3D.new()
		world.add_child(walker)
		var ahead := eye - Vector3(0, 0, 3.0 if args["patch"] == "near" else 0.0)
		walker.position = Vector3(ahead.x, land.get_height(ahead), ahead.z)
		prints = GroundSurface3D.new()
		prints.light_budget = true
		prints.keep_ruts = false
		prints.ground_type = GroundSurface3D.GROUND_SOIL
		prints.material = land.material
		if args["patch"] == "coarse":
			prints.near_field = false
			prints.wind_ripples = false
			prints.detail_spacing = 0.125
			prints.outer_spacing = 0.5
		elif args["patch"] == "near":
			prints.deform_extent = 16.0
			prints.deform_resolution = 256
			prints.near_extent = 4.0
			prints.near_resolution = 256
			prints.wind_ripples = args.has("ripples")
		world.add_child(prints)
		prints.follow_target = prints.get_path_to(walker)
		prints.height_source = prints.get_path_to(land)
		for i in 8:
			await physics_frame
		for i in 12:
			var step := eye + Vector3(0.12 if i % 2 == 0 else -0.12, 0, -2.0 - (0.25 if args["patch"] == "near" else 0.7) * i)
			prints.press(step, 0.13, land.get_height(step) - 0.06)
			await physics_frame
	print("crater centre projects to %s of %s" % [cam.unproject_position(at), get_root().get_visible_rect().size])
	var out: String = args.get("out", "/tmp")
	var tag := "raster" if raster else "pt"
	if not args.has("only-after"): # --only-after: the crater's still alone, in half the time
		await _settle("before")
		get_root().get_texture().get_image().save_png("%s/crater_before_%s.png" % [out, tag])
	# Pages the VT bakes over 120 frames with nothing changing, then over the 120 after the edit.
	var vt: TerrainVirtualTexture = land.get_virtual_texture()
	var idle := 0
	if vt and not args.has("only-after"):
		for i in 120:
			await RenderingServer.frame_post_draw
			idle += vt.get_baked_last_frame()
	var builds0: int = land.get_stats()["mesh_builds"]
	# --edit-off=DX: the crater that far along x from the view's centre (pages near the view should not rebake).
	var ep := at + Vector3(float(args.get("edit-off", "0")), 0, 0)
	ep.y = land.get_height(ep)
	land.add_crater(ep, r)
	land.flush_edits()
	if vt and not args.has("only-after"):
		var after := 0
		for i in 120:
			await RenderingServer.frame_post_draw
			after += vt.get_baked_last_frame()
		print("VT pages baked in 120 frames: %d with nothing changing, %d after the edit" % [idle, after])
	await _settle("after")
	# --still=N: pages baked over N more frames of the settled view. Any is a page that lost its slot to another one: with
	# a pool smaller than the pages asked for (rendering/terrain/virtual_texture/cache_pages) they must not trade places.
	# --wobble=PIXELS: the view turns by up to that many pixels from frame to frame, as in a hand; the feedback reads one
	# pixel in 64, always the same ones in a view that never moves.
	vt = land.get_virtual_texture()
	if vt and args.has("still"):
		var again := PackedInt32Array()
		var turn := cam.rotation
		for i in int(args["still"]):
			if i % 30 == 0:
				again.append(0)
			var wobble := deg_to_rad(cam.fov) / get_root().size.y * float(args.get("wobble", "0"))
			cam.rotation = turn + Vector3(sin(i * 2.4), cos(i * 1.7), 0) * wobble
			await RenderingServer.frame_post_draw
			again[-1] += vt.get_baked_last_frame()
		print("VT pages baked again with a still view, per 30 frames: %s; hit %.1f%% asked %d of %d slots" % [again, vt.get_feedback_held_share() * 100.0, vt.get_feedback_count(), vt.get_capacity()])
	get_root().get_texture().get_image().save_png("%s/crater_after_%s.png" % [out, tag])
	# --sun-turn=DEG: the sun goes round by DEG in steps of --sun-step a frame, a still as it stops (ledge shadows baked
	# for an earlier sun), then one settled.
	if args.has("sun-turn"):
		var step := float(args.get("sun-step", "0.2"))
		var turned := 0
		for i in int(float(args["sun-turn"]) / step):
			sun.rotate_y(deg_to_rad(step))
			land.update_lods_from_camera()
			await RenderingServer.frame_post_draw
			turned += vt.get_baked_last_frame() if vt else 0
		print("VT pages baked as the sun turned: %d" % turned) # none in a path traced view
		get_root().get_texture().get_image().save_png("%s/sun_moving_%s.png" % [out, tag])
		await _settle("sun still")
		get_root().get_texture().get_image().save_png("%s/sun_still_%s.png" % [out, tag])
	# --ab=setting,...: per setting under rendering/ (or ground/, named whole; a+b: both at once), the still view's GPU time with it on and off by turns, in one launch,
	# and the pictures of the first two turns (ab_<setting>_<on|off>.png).
	if args.has("ab"):
		var rid := get_root().get_viewport_rid()
		RenderingServer.viewport_set_measure_render_time(rid, true)
		for name in String(args["ab"]).split(","):
			var switched := Array(name.split("+")).map(func(s: String) -> String: return s if s.begins_with("ground/") else "rendering/" + s)
			for turn in int(args.get("ab-turns", "4")):
				var on := turn % 2 == 0
				for setting: String in switched:
					ProjectSettings.set_setting(setting, on)
				for i in int(args.get("ab-settle", "24")): # reports settle, then the timings are the new shader's
					await RenderingServer.frame_post_draw
				var times: Array[float] = []
				for i in int(args.get("ab-time", "10")):
					await RenderingServer.frame_post_draw
					times.append(RenderingServer.viewport_get_measured_render_time_gpu(rid))
				times.sort()
				var stats := land.get_stats()
				print("AB %s %s page=%d split=%d reports=%s median=%.1f min=%.1f ms" % [name, "on" if on else "off", stats["page_shader_draws"], stats["page_split_draws"], stats["page_reports"], times[times.size() / 2], times[0]])
				if prints:
					print("AB patch: %d triangles, %d fine tiles" % [prints.get_patch_triangle_count(), prints.get_fine_tile_count()])
				if turn < 2:
					get_root().get_texture().get_image().save_png("%s/ab_%s_%s.png" % [out, name.get_file(), "on" if on else "off"])
			for setting: String in switched:
				ProjectSettings.set_setting(setting, true)
	# --pages-check: with always_pages on no pixel may run the full material nor go without a page, prints, stones and cliffs in
	# view too; off, some must (so the count counts). With --ssao the same of the depth pass that writes normals. Pictures:
	# pages_on.png, pages_off.png.
	if args.has("pages-check"):
		var ok := true
		var with_pages := 0
		for on: bool in [true, false, true]:
			ProjectSettings.set_setting("rendering/terrain/virtual_texture/always_pages", on)
			for i in int(args.get("ab-settle", "40")):
				await RenderingServer.frame_post_draw
			get_root().get_texture().get_image().save_png("%s/pages_%s.png" % [out, "on" if on else "off"])
			var s0 := land.get_stats()
			for i in int(args.get("ab-time", "20")):
				await RenderingServer.frame_post_draw
			var s1 := land.get_stats()
			var n := {}
			for k: String in ["ground_from_pages", "ground_full_material", "ground_without_page", "ground_coarser_page", "ground_other_face"]:
				n[k] = int(s1[k]) - int(s0[k])
			var good: bool = n["ground_from_pages"] > 0 and (n["ground_full_material"] + n["ground_without_page"] == 0 if on else n["ground_full_material"] > 0)
			if env.ssao_enabled: # the depth pass then draws the ground for its normals, with the page shader too
				n["normals_surfaces_color"] = int(RenderingServer.get_perf_feature_counters()["normals_surfaces_color"])
				# Off, the tiles that need no blend still have the page shader whole.
				with_pages = n["normals_surfaces_color"] if on else with_pages
				good = good and n["normals_surfaces_color"] > 0 if on else good and n["normals_surfaces_color"] < with_pages
			ok = ok and good
			print("PAGES_CHECK always_pages %s: %s %s" % ["on" if on else "off", n, "PASS" if good else "FAIL"])
		print("PAGES_CHECK_RESULT %s" % ("PASS" if ok else "FAIL"))
	# --split-view: which pixels of the patch the page shader draws: grey in split_view.png, where its pick chooses them, and
	# in split_flat.png, where it draws the whole patch (raster_flat_test).
	if args.has("split-view") and prints:
		var vt_setting := "rendering/terrain/virtual_texture/"
		ProjectSettings.set_setting(vt_setting + "patch_page_shader", false)
		await RenderingServer.frame_post_draw
		for child in prints.get_children(true):
			if child is MeshInstance3D and child.material_override is TerrainMaterial3D:
				var ground: TerrainMaterial3D = child.material_override
				RenderingServer.instance_geometry_set_color_material(child.get_instance(), ground.get_page_material(true), ground.get_page_pick_material())
		for i in 12:
			await RenderingServer.frame_post_draw
		get_root().get_texture().get_image().save_png("%s/split_view.png" % out)
		ProjectSettings.set_setting(vt_setting + "patch_page_shader", true)
		ProjectSettings.set_setting(vt_setting + "raster_flat_test", true)
		for i in 12:
			await RenderingServer.frame_post_draw
		get_root().get_texture().get_image().save_png("%s/split_flat.png" % out)
		ProjectSettings.set_setting(vt_setting + "raster_flat_test", false)
	# --vt-truth: what the pages do to the picture. The view with the pages read (vt_pages.png), with the blend per pixel
	# (vt_blend.png), both through TAA, and the blend at 4 x 4 the pixels (vt_truth.png, to be averaged down). vt_missing.png:
	# the pages read, with the blend where one is missing instead of the next coarser page (virtual_texture/next_coarser off).
	if args.has("vt-truth"):
		var reads := "rendering/terrain/virtual_texture/reads"
		var base := get_root().size
		var next := "rendering/terrain/virtual_texture/next_coarser"
		var short := {} # the share of the pixels missing a page, per shot
		for shot in [["vt_pages", true, 1], ["vt_missing", true, 1], ["vt_blend", false, 1], ["vt_truth", false, 4]]:
			ProjectSettings.set_setting(reads, shot[1])
			ProjectSettings.set_setting(next, shot[0] != "vt_missing")
			get_root().size = base * int(shot[2])
			get_root().use_taa = int(shot[2]) == 1
			for i in 40 if int(shot[2]) == 1 else 12:
				await RenderingServer.frame_post_draw
			get_root().get_texture().get_image().save_png("%s/%s.png" % [out, shot[0]])
			var needs: Vector3i = land.get_stats().get("page_reports", Vector3i())
			short[shot[0]] = float(needs.y) / maxi(needs.x + needs.y + needs.z, 1)
			print("VT_TRUTH %s %s pixels served, missing a page, on the blend: %s" % [shot[0], get_root().get_texture().get_size(), needs])
		if short["vt_missing"] > 0.01: # a cache too small for the view (cache_pages in override.cfg)
			print("VT_NEXT %s: %.1f%% of the pixels miss a page with the next coarser one read, %.1f%% without" % ["PASS" if short["vt_pages"] < short["vt_missing"] else "FAIL", short["vt_pages"] * 100.0, short["vt_missing"] * 100.0])
		ProjectSettings.set_setting(reads, true)
	# --time=N: the still view's GPU time over N frames, for A/Bs of the ground's shader (--mset).
	if args.has("time"):
		var vp := get_root().get_viewport_rid()
		RenderingServer.viewport_set_measure_render_time(vp, true)
		var ms: Array[float] = []
		for i in int(args["time"]) + 4:
			await RenderingServer.frame_post_draw
			if i >= 4:
				ms.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
		ms.sort()
		print("GPU_TIME median=%.2f min=%.2f ms over %d frames" % [ms[ms.size() / 2], ms[0], ms.size()])
	# --move=M: the camera goes forward M metres over 40 frames, a still every 4th (pages missing on the way, tiles changing
	# shader), with the draws on the page shader at each.
	if args.has("move"):
		var draws := PackedInt32Array()
		var missing := 0.0 # the share of the pixels left to the full shader for a page not held
		var shadow_tris := 0 # drawn into the sun's cached shadows on the way: a tile changing shader must add none
		for i in 40:
			cam.global_position -= cam.global_basis.z * float(args["move"]) / 40.0
			land.update_lods_from_camera()
			await RenderingServer.frame_post_draw
			draws.append(land.get_stats()["page_shader_draws"])
			var reports: Vector3i = land.get_stats().get("page_reports", Vector3i())
			missing += float(reports.y) / maxi(reports.x + reports.y + reports.z, 1) / 40.0
			shadow_tris += RenderingServer.viewport_get_render_info(get_root().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)
			if i % 4 == 3:
				get_root().get_texture().get_image().save_png("%s/move_%02d_%s.png" % [out, i, tag])
		print("MOVE page shader draws per frame: ", draws)
		print("MOVE pixels missing a page: %.2f%%" % (missing * 100.0))
		print("MOVE shadow triangles drawn: ", shadow_tris)
	if args.has("both"):
		raster = false
		env.pathtracing_enabled = true
		await _settle("path traced")
		get_root().get_texture().get_image().save_png("%s/crater_after_pt.png" % out)
	# --page-ab=N: path traced, N frames each with the camera's ground hits on the blend-free shader first
	# (rendering/pathtracing/cheap_camera_hits) and without, twice: on, off, on2, off2. A still of each at --page-spp=S
	# samples; their times with --gpu-profile, the share of hits it serves with TERRAIN_VT_STATS=1 in the environment.
	# --ab-setting=rendering/... switches another setting read every frame instead (rendering/pathtracing/diffuse_hit_groups).
	if args.has("page-ab"):
		for mode in ["on", "off", "on2", "off2"]:
			ProjectSettings.set_setting(args.get("ab-setting", "rendering/pathtracing/cheap_camera_hits"), mode.begins_with("on"))
			print("PAGE_AB %s" % mode)
			for i in int(args["page-ab"]):
				await RenderingServer.frame_post_draw
			env.pathtracing_samples_per_pixel = int(args.get("page-spp", "4"))
			for i in 3:
				await RenderingServer.frame_post_draw
			get_root().get_texture().get_image().save_png("%s/page_%s.png" % [out, mode])
			env.pathtracing_samples_per_pixel = int(args.get("spp", "4"))
	var st := land.get_stats()
	print("edit: %.2f ms, %d chunks, %d meshes built since; crater floor %.2f m down; page shader on %d of %d draws" % [st["last_edit_msec"], st["last_edit_chunks"], int(st["mesh_builds"]) - builds0, -land.get_edit_offset(ep), st["page_shader_draws"], st["instances"]])
	# --leave: the landscape goes as when a level closes; its page cache's memory must go with it (run it with
	# --render-thread separate too, where only the render thread may free it).
	if args.has("leave"):
		vt = null
		var held := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
		land.free()
		for i in 8:
			await RenderingServer.frame_post_draw
		var left := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
		print("LEAVE texture memory %.0f MB with the landscape, %.0f MB after it" % [held / 1048576.0, left / 1048576.0])
	quit(0)
