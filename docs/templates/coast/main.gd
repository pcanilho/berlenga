extends Node3D
# Coast template (docs/ideas/how-to-guides.md). Open main.tscn in the editor, or render its frames:
#   godot --path docs/templates/coast -- [--step=N] [--knob=name=value] [--frames=N] [--raster] --out=frame.png
#   --step=N           only the guide's first N steps (1 terrain and headland, 2 sea, 3 dune plants, 4 light and
#                      weather); the default is all of them
#   --knob=name=value  one "Change it" setting, as the guide lists it
#   --frames=N         frames drawn before --out is saved (default 32)
#   --raster           raster only (the scene path traces otherwise)
#   --cam=x,y,z --look=x,y,z [--cam-agl=H]  another view (H m over the ground when given)
#   --scans=DIR        the optional last step: load the CC0 scanned textures from DIR (the art repository's
#                      terrain_layers folder) over the engine's own materials

var args := {}
var exposure_knob := Vector2(-1, -1)
var swell_knob := -1.0

# Before the children are ready: the generator builds the ground and its water in its own _ready, so the knobs
# and steps that change them are set first.
func _enter_tree() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--"):
			var kv := a.substr(2).split("=", true, 1)
			args[kv[0]] = kv[1] if kv.size() > 1 else ""
	if args.has("knob"):
		var kv := String(args["knob"]).split("=", true, 1)
		_knob(kv[0], kv[1] if kv.size() > 1 else "")
	var step := int(args.get("step", "4"))
	# Steps not yet taken are switched off, in the guide's order.
	if step < 2:
		$Terrain.water_on_ready = false
	if step < 3:
		$Grass.free()
	if step < 4:
		$Weather.cloud_cover = 0.0

func _ready() -> void:
	_t("terrain")
	# The optional last step: scanned textures, where the reader has fetched them. Without them the scene keeps the
	# engine's procedural materials, which every frame of the guide before this step shows.
	if args.has("scans"):
		var dir := String(args["scans"])
		$Ground.material.load_scan_set(dir, PackedStringArray(["sand", "beach"]), "")
	# The sea is the generator's own, unsaved child: its swell is set once it exists.
	if swell_knob >= 0.0:
		for sea in $Terrain.find_children("*", "PhysXWaterSurface3D", true, false):
			sea.swell_height = swell_knob
	var env: Environment = $Environment.environment
	env.pathtracing_enabled = not args.has("raster") and not Engine.is_editor_hint()
	# Path traced frames go through DLSS at scale 1.0 (DLAA), as the fork ships them: Ray Reconstruction denoises only
	# inside DLSS's upscale, and without it the frame is traced with no denoiser at all.
	if env.pathtracing_enabled:
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = 1.0
	if int(args.get("step", "4")) >= 3:
		_grow_dune_plants.call_deferred()
	if args.has("cam"):
		var c := String(args["cam"]).split_floats(",")
		var l := String(args.get("look", "0,0,0")).split_floats(",")
		var pos := Vector3(c[0], c[1], c[2])
		if args.has("cam-agl"):
			_place_camera_over_ground.call_deferred(pos, Vector3(l[0], l[1], l[2]), float(args["cam-agl"]))
		else:
			$Hero.look_at_from_position(pos, Vector3(l[0], l[1], l[2]))
	if args.has("out"):
		_shoot.call_deferred(String(args["out"]))

# The plants' species are built by their makers on load: a saved species would carry its meshes in the scene.
func _grow_dune_plants() -> void:
	var data: TerrainDataMap3D = $DataMap
	# The rivers and the sea are the generator's own, unsaved children: the data map takes them once they exist,
	# so the plants know where the water is (the sea floor is not dry land).
	# The rivers lay their channel sections on their first physics frame (they ray the ground), so a map baked
	# before then has no rivers in it: no water distance along them, and no waterside plants.
	# Two physics frames put the ground's collision in the world; a river still without sections then is rebuilt
	# once, not waited on frame by frame (a software renderer takes a minute a frame, and a river too short for
	# two sections never gets them).
	for i in 2:
		await get_tree().physics_frame
	var unbuilt := 0
	for r in $Terrain.find_children("*", "PhysXRiver3D", true, false):
		if r.get_section_count() < 2:
			r.rebuild()
			if r.get_section_count() < 2:
				unbuilt += 1
	_t("rivers (%d without sections)" % unbuilt)
	var water: Array[NodePath] = []
	for w in $Terrain.find_children("*", "", true, false):
		if w is PhysXRiver3D or w.has_method("get_water_level"):
			water.append(data.get_path_to(w))
	data.water_sources = water
	data.bake()
	_t("data map")
	var season: Dictionary = $Weather.get_season()
	var biome := Biome.new()
	# The dune line by its sand's stability, and the slacks behind it by their summer water table.
	for stand in [PlantGenerator.DUNES_EMBRYO, PlantGenerator.DUNES_MOBILE, PlantGenerator.DUNES_FIXED, PlantGenerator.DUNES_SLACK]:
		for sp in PlantGenerator.make_dunes(stand, 3, true, season):
			if exposure_knob.x >= 0.0:
				sp.coast_exposure_range = exposure_knob
			biome.species.append(sp)
	var plants: VegetationField3D = $DunePlants
	plants.biome = biome
	plants.populate()
	_t("plants")

func _knob(name: String, value: String) -> void:
	match name:
		"wind":
			$Weather.wind_speed = float(value)
		"day":
			# The sea's measured tide follows the clock: day 21 is low water at 16:00, day 15 high water.
			$SkyClock.day = int(value)
		"swell_height":
			swell_knob = float(value)
		"exposure":
			var e := value.split(",")
			exposure_knob = Vector2(float(e[0]), float(e[1]))
		_:
			push_warning("unknown knob %s" % name)

var camera_pending := false

# --cam-agl=H: the camera H m over the generated ground at x, z (the y of --cam is ignored). The ground's heights
# are not readable on the first frame, so the camera waits for them (and the frame waits for the camera).
func _place_camera_over_ground(pos: Vector3, look: Vector3, agl: float) -> void:
	camera_pending = true
	var h: float = $Terrain.get_height(pos)
	var waited := 0
	while not is_finite(h) and waited < 600:
		await get_tree().process_frame
		waited += 1
		h = $Terrain.get_height(pos)
	if is_finite(h):
		pos.y = h + agl
		$Hero.look_at_from_position(pos, look)
	else:
		push_warning("no ground height at %s: camera left where it was" % pos)
	camera_pending = false

func _shoot(out: String) -> void:
	while camera_pending:
		await get_tree().process_frame
	# The view, so a frame can be reproduced from its log alone.
	var cam: Camera3D = $Hero
	var fwd := -cam.global_basis.z
	print("camera %.1f,%.1f,%.1f looking along %.3f,%.3f,%.3f, fov %.0f, args %s" % [cam.global_position.x, cam.global_position.y, cam.global_position.z, fwd.x, fwd.y, fwd.z, cam.fov, " ".join(OS.get_cmdline_user_args())])
	# The path tracer builds its surfaces under a per-frame budget, and a material's hit group in a pipeline rebuild that
	# runs in the background (seconds to minutes): until both are done some surfaces are left out of the frame. The
	# frames that accumulate start once the renderer says path tracing is ready (--pt-wait-max seconds, default 600),
	# and run again when a material arrived while they ran (the world still building around the camera).
	var n := int(args.get("frames", "32"))
	var t0 := Time.get_ticks_msec()
	for attempt in 3:
		if not args.has("raster"):
			await _wait_for_path_tracer()
		t0 = Time.get_ticks_msec()
		for i in n:
			await get_tree().process_frame
		if args.has("raster") or _pt_ready():
			break
		_t("path tracer not ready after the frames (%s): again" % _not_ready_reasons())
	_t("%d frames, %.1f s each" % [n, (Time.get_ticks_msec() - t0) / 1000.0 / maxf(n, 1)])
	await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(out)
	print("saved ", out)
	get_tree().quit(0)

# Ready: no surface pending, no pipeline or hit group compiling. (Stale geometry, a moving deformer held back a
# frame, is left out: in wind it comes and goes all the time.)
func _pt_ready() -> bool:
	var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	return (int(RenderingServer.get_rendering_not_ready_reasons()) & mask) == 0

# Waits until the path tracer is ready: two traced frames first, since nothing is pending before the first one has
# looked at the scene.
func _wait_for_path_tracer() -> void:
	var start := Time.get_ticks_msec()
	var limit := float(args.get("pt-wait-max", "600")) * 1000.0
	var frames := 0
	while frames < 2 or (not _pt_ready() and Time.get_ticks_msec() - start < limit):
		await RenderingServer.frame_post_draw
		frames += 1
	if _pt_ready():
		_t("path tracer ready after %d frames, %.1f s" % [frames, (Time.get_ticks_msec() - start) / 1000.0])
	else:
		push_warning("path tracer still not ready after %.0f s (%s): shooting anyway" % [limit / 1000.0, _not_ready_reasons()])

func _not_ready_reasons() -> String:
	var r := RenderingServer.get_rendering_not_ready_reasons()
	var names := PackedStringArray()
	if r & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION:
		names.append("pipelines compiling")
	if r & RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION:
		names.append("hit groups compiling")
	if r & RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES:
		names.append("%d surfaces pending" % get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES))
	if r & RenderingServer.RENDERING_NOT_READY_RT_STALE_GEOMETRY:
		names.append("geometry stale")
	return ", ".join(names) if not names.is_empty() else "ready"

# Startup timing, printed as each stage ends (seconds since launch).
func _t(stage: String) -> void:
	print("%7.1f s  %s" % [Time.get_ticks_msec() / 1000.0, stage])
