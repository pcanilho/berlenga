extends Node3D
# Snowy ridge template (docs/ideas/how-to-guides.md). Open main.tscn in the editor, or render its frames:
#   godot --path docs/templates/snowy_ridge -- [--step=N] [--knob=name=value] [--frames=N] [--raster] --out=frame.png
#   --step=N           only the guide's first N steps (1 terrain and ridge, 2 rocks, 3 snow, 4 light and weather);
#                      the default is all of them
#   --knob=name=value  one "Change it" setting, as the guide lists it
#   --frames=N         frames drawn before --out is saved (default 32)
#   --detail           the close view of a lee slope the knobs are judged from
#   --no-rocks         leave the rocks out (to tell stones from snow in a frame)
#   --raster           raster only (the scene path traces otherwise)
#   --set=setting:value  one project setting, e.g. --set=rendering/pathtracing/sky_light_sampling:0
#   --scans=DIR        the optional last step: load the CC0 scanned textures from DIR (the art repository's
#                      terrain_layers folder) over the engine's own materials

var args := {}
var storm_wind := 15.0 # m/s while the fresh snow drifts
var crust := 0.0 # m of wind or sun crust on top, 0 for none

func _enter_tree() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--"):
			var kv := a.substr(2).split("=", true, 1)
			args[kv[0]] = kv[1] if kv.size() > 1 else ""
	if args.has("set"):
		var sv := String(args["set"]).split(":", true, 1)
		ProjectSettings.set_setting(sv[0], float(sv[1]))
	if args.has("knob"):
		var kv := String(args["knob"]).split("=", true, 1)
		_knob(kv[0], kv[1] if kv.size() > 1 else "")
	var step := int(args.get("step", "4"))
	if step < 2 or args.has("no-rocks"):
		$Rocks.free()
	if step < 3:
		for n in ["Snow", "SnowSurface", "Cornices"]:
			get_node(n).free()
	if step < 4:
		$Weather.cloud_cover = 0.0
	# The close view the knobs and the scans are judged from: a lee slope 260 m along from the hero view. The snow
	# follows Hero (its drift relief covers 96 m round it), so Hero itself moves.
	if args.has("cam"):
		var c := String(args["cam"]).split_floats(",")
		var l := String(args.get("look", "0,0,0")).split_floats(",")
		$Hero.look_at_from_position(Vector3(c[0], c[1], c[2]), Vector3(l[0], l[1], l[2]))
	if args.has("detail"):
		$Hero.look_at_from_position(Vector3(-135, 545, -320), Vector3(-110, 528, -298))

func _ready() -> void:
	_t("terrain")
	# The optional last step: scanned textures, where the reader has fetched them. Without them the scene keeps the
	# engine's procedural materials, which every frame of the guide before this step shows.
	if args.has("scans"):
		var dir := String(args["scans"])
		$Ground.material.load_scan_set(dir)
		if has_node("Rocks"):
			$Rocks.load_scan_set(dir)
	var env: Environment = $Environment.environment
	env.pathtracing_enabled = not args.has("raster") and not Engine.is_editor_hint()
	# Path traced frames go through DLSS at scale 1.0 (DLAA), as the fork ships them: Ray Reconstruction denoises only
	# inside DLSS's upscale, and without it the frame is traced with no denoiser at all.
	if env.pathtracing_enabled:
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = 1.0
	if has_node("Snow"):
		_lay_snow.call_deferred()
	elif args.has("out"):
		_shoot.call_deferred(String(args["out"]))

# The winter, then the last storm: the baked season lays the snow line and the lee loading over the whole map,
# 60 mm of water as fresh snow falls on it, and twelve hours of storm wind drift it before the frame.
func _lay_snow() -> void:
	_t("ready")
	var data: TerrainDataMap3D = $DataMap
	data.bake()
	_t("data map")
	var snow: SnowCover3D = $Snow
	var half: Vector2 = $Terrain.size * 0.5
	# The winter on 16 m cells: the snow line and the lee loading at the ridge's scale. The close drifts come from
	# the cover's own 1 m cells round Hero; 8 m cells here took four times as long to open for the same picture.
	snow.bake_climate(Rect2(-half, $Terrain.size), int(args.get("climate-res", "128")))
	_t("snow climate")
	snow.add_snow(60.0, 100.0, true)
	_t("fresh snow")
	var weather: WeatherMap3D = $Weather
	var calm: float = weather.wind_speed
	weather.wind_speed = storm_wind
	weather.snap_to_settings()
	for i in 4:
		snow.advance(3.0 * 3600.0)
		while snow.is_updating():
			await get_tree().process_frame
		_t("drift %d of 4" % (i + 1))
	if crust > 0.0:
		snow.add_crust(crust, 2.0)
	# The camera stands on the snow, not in it: a fixed height can end inside a drift (the storm knobs change the
	# depth), where the snow's surface is culled from below and the ground under the pack shows through.
	var cam: Camera3D = $Hero
	var p := cam.global_position
	var top := snow.sample_ground_height(p) + snow.get_depth_at(p) + 1.7
	if p.y < top:
		cam.global_position.y = top
		_t("camera lifted %.1f m onto the snow" % (top - p.y))
	weather.wind_speed = calm
	weather.snap_to_settings()
	if args.has("out"):
		_shoot(String(args["out"]))

func _knob(name: String, value: String) -> void:
	match name:
		"wind":
			storm_wind = float(value)
		"curvature":
			$Snow.wind_curvature_length = float(value)
		"crust":
			crust = float(value)
		"time":
			$SkyClock.time_of_day = float(value)
		_:
			push_warning("unknown knob %s" % name)

func _shoot(out: String) -> void:
	# The view, so a frame can be reproduced from its log alone.
	var cam: Camera3D = $Hero
	var fwd := -cam.global_basis.z
	print("camera %.1f,%.1f,%.1f looking along %.3f,%.3f,%.3f, fov %.0f, args %s" % [cam.global_position.x, cam.global_position.y, cam.global_position.z, fwd.x, fwd.y, fwd.z, cam.fov, " ".join(OS.get_cmdline_user_args())])
	# The rocks stream in round the camera, a few milliseconds of building a frame so a game never stalls. A still
	# waits for the cells in view, so the budget is raised meanwhile: on a slow renderer (software Vulkan takes
	# seconds a frame) the default budget left the start waiting hundreds of frames.
	var wait := 0
	if has_node("Rocks"):
		var rocks: RockField3D = $Rocks
		var budget := rocks.build_budget_msec
		rocks.build_budget_msec = 500.0
		# Placed now without drawing frames (the workers still place them); the frame loop below takes what is left.
		await get_tree().process_frame
		var tf := Time.get_ticks_msec()
		rocks.finish_streaming()
		_t("rocks placed without frames in %.1f s" % ((Time.get_ticks_msec() - tf) / 1000.0))
		while rocks.get_cells_pending() > 0 and wait < 600:
			await get_tree().process_frame
			wait += 1
		rocks.build_budget_msec = budget
	_t("rocks (%d frames)" % wait)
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
