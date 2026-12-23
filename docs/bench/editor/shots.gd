@tool
# Editor screenshots of the level-design tools (docs/ideas/editor-tools.md), for the site.
# Opens world.tscn in the editor, sets one tool up as a designer would and saves the editor window.
# xvfb-run -a -s "-screen 0 1920x1080x24" godot --path docs/bench/editor --editor world.tscn -- --shot=preview
# Shots: preview, paint, plant, river, keepout, sculpt, sun, mix, setup, shotlist, map, freezes. Writes shots/<name>.png and quits.
extends Node

var args := {}
var tree_gen: TreeGenerator # kept alive: the species build their near leaves from it


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if not Engine.is_editor_hint() or not args.has("shot"):
		return
	_run.call_deferred(args["shot"])


func _ei():
	return Engine.get_singleton("EditorInterface")


func _wait(s: float) -> void:
	# Frames, not a SceneTree timer: those do not run in the editor.
	var end := Time.get_ticks_msec() + int(s * 1000.0)
	while Time.get_ticks_msec() < end:
		await get_tree().process_frame


func _select(n: Node) -> void:
	var sel = _ei().get_selection()
	sel.clear()
	sel.add_node(n)
	_ei().edit_node(n)


# The editor's own controls, found by class and text (the paint tool's toolbar).
func _find(cls: String, text := "") -> Control:
	for c in _ei().get_base_control().find_children("*", cls, true, false):
		if c.is_visible_in_tree() and (text == "" or c.get("text") == text):
			return c
	return null


func _choose(opt: OptionButton, text: String) -> void:
	for i in opt.item_count:
		if opt.get_item_text(i) == text or opt.get_item_text(i) == text.capitalize():
			opt.select(i)
			opt.item_selected.emit(i)
			return
	push_error("no option " + text)


func _spin_after(label: String, value: float) -> void:
	var l := _find("Label", label)
	if l == null:
		return
	var p := l.get_parent()
	var s = p.get_child(l.get_index() + 1)
	if s is SpinBox:
		s.allow_greater = true
		s.max_value = maxf(s.max_value, value)
		s.value = value


# A left-button drag across the editor's 3D view, in its own pixels (0..1 of its size).
func _stroke(from: Vector2, to: Vector2, steps := 24, shift := false, on: Control = null) -> void:
	var vp = _ei().get_editor_viewport_3d(0)
	var container := (on if on else vp.get_parent()) as Control
	var r := container.get_global_rect()
	var a := r.position + r.size * from
	var b := r.position + r.size * to
	var mm := InputEventMouseMotion.new()
	mm.position = a
	mm.global_position = a
	Input.parse_input_event(mm)
	await get_tree().process_frame
	var mb := InputEventMouseButton.new()
	mb.button_index = MOUSE_BUTTON_LEFT
	mb.pressed = true
	mb.button_mask = MOUSE_BUTTON_MASK_LEFT
	mb.shift_pressed = shift
	mb.position = a
	mb.global_position = a
	Input.parse_input_event(mb)
	for i in steps + 1:
		await get_tree().process_frame
		var m := InputEventMouseMotion.new()
		m.position = a.lerp(b, float(i) / steps)
		m.global_position = m.position
		m.button_mask = MOUSE_BUTTON_MASK_LEFT
		m.shift_pressed = shift
		m.relative = (b - a) / steps
		Input.parse_input_event(m)
	await get_tree().process_frame
	var up := InputEventMouseButton.new()
	up.button_index = MOUSE_BUTTON_LEFT
	up.pressed = false
	up.position = b
	up.global_position = b
	Input.parse_input_event(up)
	await get_tree().process_frame
	# Leave the cursor where the brush shows, mid-stroke.
	var rest := InputEventMouseMotion.new()
	rest.position = a.lerp(b, 0.5)
	rest.global_position = rest.position
	Input.parse_input_event(rest)


func _ready_world(w: Node) -> bool:
	if w.get_node_or_null("Generator") == null:
		return true # a bare scene (sun.tscn)
	var veg = w.get_node_or_null("Vegetation")
	var land = w.get_node_or_null("Landscape")
	return veg != null and land != null and w.get_node("Generator").has_result() and int(land.get_stats().get("chunks", 0)) > 0


func _run(shot: String) -> void:
	print("SHOT start ", shot)
	var w: Node = null
	for i in 600:
		w = _ei().get_edited_scene_root()
		# The editor may first reopen the last session's scene: wait for the one shots.sh opened.
		if w and w.scene_file_path == "res://" + String(args.get("scene", "world.tscn")) and _ready_world(w):
			break
		await get_tree().process_frame
	# The editor finishes loading its layout after the scene opens (a progress dialog runs the frames meanwhile).
	var quiet := 0
	while quiet < 30:
		var busy := false
		for d in get_tree().root.find_children("*", "ProgressDialog", true, false):
			busy = busy or d.visible
		quiet = 0 if busy else quiet + 1
		await get_tree().process_frame
	print("SHOT world ready: ", w != null and _ready_world(w), " fps ", Engine.get_frames_per_second())
	if args.has("watch_env"):
		_watch_env()
	var bare: bool = w.get_node_or_null("Generator") == null
	if args.get("water", "1") == "0" and not bare:
		w.get_node("Generator").water_on_ready = false # debug: no generated sea or lakes
	await _wait(float(args.get("settle", "6")))
	var veg = w.get_node_or_null("Vegetation")
	if shot == "probe":
		_probe(w)
		get_tree().quit()
		return
	if args.get("dress", "1") == "1" and not bare:
		await _dress(w)
	if args.has("record") and shot != "plant":
		_record(args["record"]) # frames of the editor window from here until the shot is saved
	match shot:
		"preview":
			_select(veg)
		"paint":
			_select(veg)
			await _wait(0.5)
			var b := _find("Button", "Paint Mask")
			b.button_pressed = true
			await _wait(0.3)
			_choose(_slot_option(), "density_mask")
			_spin_after("Value", 0.0)
			_spin_after("Radius", 6.0)
			_spin_after("Strength", 1.0)
			await _wait(0.3)
			await _stroke(Vector2(0.3, 0.62), Vector2(0.7, 0.55))
		"plant":
			# Plants painted back in: a strip is cleared first (density 0, before recording), then painted with 1.
			var f := _focus()
			veg.density_mask_rect = Rect2(f.x - 150.0, f.z - 150.0, 300.0, 300.0) # the brush paints a new map over it
			if args.has("stream_radius"):
				veg.stream_radius = float(args["stream_radius"]) # fewer trees to draw under software rendering
			_select(veg)
			await _wait(0.5)
			_find("Button", "Paint Mask").button_pressed = true
			await _wait(0.3)
			_choose(_slot_option(), "density_mask")
			_spin_after("Radius", float(args.get("radius", "8")))
			_spin_after("Strength", 1.0)
			var a := Vector2(float(args.get("ax", "0.25")), float(args.get("ay", "0.6")))
			var b := Vector2(float(args.get("bx", "0.75")), float(args.get("by", "0.55")))
			_spin_after("Value", 0.0)
			await _wait(0.3)
			await _stroke(a, b, int(args.get("steps", "24")))
			await _wait(float(args.get("cleared_wait", "20")))
			if args.has("record"):
				_record(args["record"])
			_spin_after("Value", 1.0)
			await _wait(0.3)
			for k in int(args.get("passes", "1")):
				await _stroke(a, b, int(args.get("steps", "24")))
		"river":
			# A river drawn point by point, spring to mouth: each point recuts the channel and lays the water again.
			var gen = w.get_node("Generator")
			var rv := TerrainRiver3D.new()
			rv.name = "River"
			rv.width = float(args.get("width", "8"))
			rv.depth = float(args.get("depth", "2"))
			rv.discharge = float(args.get("discharge", "6"))
			rv.curve = Curve3D.new()
			gen.add_child(rv)
			rv.owner = w
			_select(rv)
			await _wait(1.0)
			var pts: Array = []
			for pair in String(args.get("path", "270,-90;150,-120;60,-150;-60,-150;-200,-120")).split(";"):
				var xz := pair.split(",")
				pts.append(Vector3(float(xz[0]), 0, float(xz[1])))
			for p in pts:
				rv.curve.add_point(Vector3(p.x, gen.get_height(p), p.z))
				await _wait(float(args.get("point_wait", "4")))
		"sun":
			# Point Sun (editor-tools.md K): a drag puts the sun where the cursor points; one undo puts it back.
			var sun := DirectionalLight3D.new()
			sun.name = "Sun"
			sun.shadow_enabled = true
			sun.rotation_degrees = Vector3(-60, 30, 0)
			w.add_child(sun)
			sun.owner = w
			# --cloud=1: a weather map with a broken deck, and a Shift drag puts the sun behind its thickest cloud.
			var cloud: bool = args.get("cloud", "0") == "1"
			var weather: Node3D = null
			if cloud:
				weather = ClassDB.instantiate("WeatherMap3D")
				weather.name = "Weather"
				w.add_child(weather)
				weather.owner = w
				weather.set("cloud_cover", float(args.get("cover", "0.5")))
				weather.set("sun_light", weather.get_path_to(sun))
			_select(sun)
			await _wait(0.5)
			var before: Transform3D = sun.global_transform
			_find("Button", "Point Sun").button_pressed = true
			await _wait(0.3)
			var end := Vector2(float(args.get("bx", "0.7")), float(args.get("by", "0.3")))
			await _stroke(Vector2(float(args.get("ax", "0.3")), float(args.get("ay", "0.3"))), end, int(args.get("steps", "12")), cloud)
			await _wait(0.5)
			var vp = _ei().get_editor_viewport_3d(0)
			var cam: Camera3D = vp.get_camera_3d()
			var want: Vector3 = cam.project_ray_normal(vp.get_visible_rect().size * end)
			if want.y < 0.0:
				want.y = 0.0
				want = want.normalized()
			var got: Vector3 = sun.global_transform.basis.z.normalized()
			if cloud:
				# The tool's search: 12 degrees either side of the pointed heading, 8 above and below its elevation.
				var view: Vector3 = -cam.global_transform.basis.z
				var f := Vector3(view.x, 0, view.z).normalized()
				var right := f.cross(Vector3.UP)
				var h := rad_to_deg(atan2(want.dot(right), want.dot(f)))
				var e := rad_to_deg(asin(clampf(want.y, -1, 1)))
				var found: Vector2 = weather.call("find_sun_behind_cloud", cam.global_position, view, Vector2(h - 12, h + 12), Vector2(maxf(e - 8, 1), e + 8))
				var hd := f.rotated(Vector3.UP, -deg_to_rad(found.x))
				var cloud_dir := (hd * cos(deg_to_rad(found.y)) + Vector3.UP * sin(deg_to_rad(found.y))).normalized()
				var base: float = weather.call("get_cloud_base_now")
				var cover_at := func(d: Vector3) -> float:
					return weather.call("get_cloud_cover_at", cam.global_position + Vector3(d.x, 0, d.z).normalized() * maxf(base - cam.global_position.y, 1.0) / tan(asin(clampf(d.y, 0.01, 1))))
				print("SUN cloud pointed (%.1f, %.1f) found (%.1f, %.1f) cover pointed %.3f found %.3f" % [h, e, found.x, found.y, cover_at.call(want), cover_at.call(cloud_dir)])
				if cover_at.call(cloud_dir) > cover_at.call(want) + 0.01:
					want = cloud_dir # else no thicker cloud near there: the sun stays where pointed
			print("SUN aimed dot %.4f (want %s got %s)" % [got.dot(want), want, got])
			await _wait(float(args.get("after", "4")))
			EditorInterface.get_editor_undo_redo().get_history_undo_redo(EditorInterface.get_editor_undo_redo().get_object_history_id(sun)).undo()
			await _wait(0.3)
			print("SUN undo restores: ", sun.global_transform.basis.is_equal_approx(before.basis))
		"mix":
			# Species mix in the field's inspector (editor-tools.md J): a slider drag sets a species' frequency, one undo
			# puts it back; the placed share shows beside it. Run on mix.tscn (SCENE=mix.tscn).
			_select(veg)
			await _wait(1.0)
			var eds: Array = _ei().get_base_control().find_children("*", "WorldMixEditor", true, false)
			print("MIX inspector shown: ", eds.size() == 1)
			if eds.size() == 1:
				var sliders: Array = eds[0].find_children("*", "HSlider", true, false)
				var mix = veg.biome.mix
				for l in eds[0].find_children("*", "Label", true, false):
					print("MIX label: ", l.text)
				var s: HSlider = sliders[1]
				s.drag_started.emit()
				for v in [0.4, 0.3, 0.2]:
					s.value = v
					await _wait(0.3)
				s.drag_ended.emit(true)
				await _wait(1.0)
				print("MIX dragged to 0.2: ", is_equal_approx(mix.get_frequency(1), 0.2))
				await _wait(float(args.get("after", "4")))
				var ur = EditorInterface.get_editor_undo_redo()
				ur.get_history_undo_redo(ur.get_object_history_id(veg)).undo()
				await _wait(0.5)
				print("MIX undo restores: ", is_equal_approx(mix.get_frequency(1), 0.505), " slider ", s.value)
		"setup":
			# Place Setup (editor-tools.md I): the bamboo meadow from the toolbar menu, dropped by a click inside an outline
			# (WorldFill3D); then a grove anchor disc dragged by its centre handle; each one undo. Run on mix.tscn.
			_select(veg)
			await _wait(1.0)
			var old_biome = veg.biome
			var mb := _find("MenuButton", "Place Setup") as MenuButton
			print("SETUP menu shown: ", mb != null)
			var t0 := Time.get_ticks_msec()
			mb.get_popup().id_pressed.emit(0)
			print("SETUP built in %d ms" % [Time.get_ticks_msec() - t0])
			await _wait(0.5)
			await _stroke(Vector2(0.5, 0.6), Vector2(0.5, 0.6), 1)
			await _wait(1.0)
			var fill := w.get_node_or_null("BambooMeadow")
			print("SETUP dropped: outline ", fill != null, " at ", fill.global_position if fill else Vector3(), ", species %d, mix %d" % [veg.biome.get_listed_species().size(), veg.biome.mix.get_species_count() if veg.biome.mix else -1])
			# A grove anchor under the drop, then its centre handle dragged 8 m along +x on screen.
			var grove = veg.biome.get_listed_species()[0]
			var c: Vector3 = fill.global_position if fill else Vector3()
			grove.patch_anchors = PackedVector3Array([Vector3(c.x, c.z, 10.0)])
			veg.biome.emit_changed()
			veg.update_gizmos()
			await _wait(1.0)
			var vp = _ei().get_editor_viewport_3d(0)
			var cam: Camera3D = vp.get_camera_3d()
			var rect: Rect2 = vp.get_visible_rect()
			var from := cam.unproject_position(Vector3(c.x, 0.3, c.z)) / rect.size
			var to := cam.unproject_position(Vector3(c.x + 8.0, 0.3, c.z)) / rect.size
			await _stroke(from, to, 8)
			await _wait(1.0)
			print("SETUP anchor dragged: ", grove.patch_anchors)
			var ur = EditorInterface.get_editor_undo_redo()
			var hist = ur.get_history_undo_redo(ur.get_object_history_id(veg))
			hist.undo()
			await _wait(0.5)
			print("SETUP anchor undo: ", grove.patch_anchors)
			await _wait(float(args.get("after", "4")))
			hist.undo()
			await _wait(0.5)
			print("SETUP undo restores: biome ", veg.biome == old_biome, ", outline gone ", w.get_node_or_null("BambooMeadow") == null)
		"shotlist":
			# Shot list (editor-tools.md round 4): a shot from the view, a second key, then a raster render (and with
			# --pair, the path-traced one) by name. Run on shot.tscn (SCENE=shot.tscn); restore it from git after.
			var sl = w.get_node("Shots")
			_select(sl)
			await _wait(1.0)
			var ne := _find("LineEdit") as LineEdit
			for le in _ei().get_base_control().find_children("*", "LineEdit", true, false):
				if le.is_visible_in_tree() and le.placeholder_text == "Shot name":
					ne = le
			ne.text = "hero"
			_find("Button", "Add Shot").pressed.emit()
			await _wait(0.5)
			print("SHOTLIST added: ", sl.get_shot_names(), " length ", sl.get_shot_length("hero"))
			var cam: Camera3D = _ei().get_editor_viewport_3d(0).get_camera_3d()
			cam.global_position += Vector3(6, 0, 0) # the editor view moves; the next key keeps it
			_find("Button", "Add Key").pressed.emit()
			await _wait(0.5)
			print("SHOTLIST keyed: length ", sl.get_shot_length("hero"), " frames ", sl.get_frame_count("hero"))
			var pair: bool = args.has("pair")
			_find("Button", "PT Pair" if pair else "Render").pressed.emit()
			var t0 := Time.get_ticks_msec()
			var rb := _find("Button", "Render") as Button
			await _wait(1.0)
			while rb.disabled and Time.get_ticks_msec() - t0 < 1200000:
				await _wait(1.0)
			for kind in (["raster", "pt"] if pair else ["raster"]):
				var dir := ProjectSettings.globalize_path("res://shots/hero/" + kind)
				var pngs := Array(DirAccess.get_files_at(dir)).filter(func(f): return f.ends_with(".png"))
				print("SHOTLIST rendered %s: %d frames (want %d) in %d s" % [kind, pngs.size(), sl.get_frame_count("hero"), (Time.get_ticks_msec() - t0) / 1000])
		"map":
			# World Map (editor-tools.md round 4): the bottom panel composes the generator's layers; a Paint Mask stroke
			# drawn on the map paints the vegetation's density mask; one undo puts it back.
			var view: Control = _ei().get_base_control().find_children("*", "WorldMapView", true, false)[0]
			view.show_panel()
			await _wait(1.0)
			var t0 := Time.get_ticks_msec()
			while not view.get_base_rect().has_area() and Time.get_ticks_msec() - t0 < 120000:
				await _wait(0.5)
			print("MAP composed: ", view.get_base_rect(), " in %d ms, view %s" % [Time.get_ticks_msec() - t0, view.size])
			veg.density_mask_rect = Rect2(-300.0, -300.0, 600.0, 600.0)
			var full := Image.create(300, 300, false, Image.FORMAT_RGBA8)
			full.fill(Color(1, 1, 1, 1))
			veg.density_mask = ImageTexture.create_from_image(full) # full density: the stroke clears a strip
			_select(veg)
			await _wait(0.5)
			_find("Button", "Paint Mask").button_pressed = true
			await _wait(0.3)
			_choose(_slot_option(), "density_mask")
			_spin_after("Value", 0.0)
			_spin_after("Radius", 30.0)
			_spin_after("Strength", 1.0)
			await _wait(0.5)
			var before: Image = veg.density_mask.get_image() if veg.density_mask else null
			await _stroke(Vector2(0.35, 0.5), Vector2(0.65, 0.5), 16, false, view)
			await _wait(1.0)
			var after: Image = veg.density_mask.get_image() if veg.density_mask else Image.create(2, 2, false, Image.FORMAT_RGBA8)
			var changed := 0
			for y in range(0, after.get_height(), 2):
				for x in range(0, after.get_width(), 2):
					if before == null or not after.get_pixel(x, y).is_equal_approx(before.get_pixel(x, y)):
						changed += 1
			print("MAP stroke changed %d sampled pixels of the density mask" % changed)
			await _wait(float(args.get("after", "2")))
			var ur = EditorInterface.get_editor_undo_redo()
			ur.get_history_undo_redo(ur.get_object_history_id(veg)).undo()
			await _wait(1.0)
			var undone: Image = veg.density_mask.get_image() if veg.density_mask else null
			var back := 0
			if before and undone:
				for y in range(0, undone.get_height(), 2):
					for x in range(0, undone.get_width(), 2):
						if not undone.get_pixel(x, y).is_equal_approx(before.get_pixel(x, y)):
							back += 1
			print("MAP undo leaves %d sampled pixels changed" % back)
			_find("Button", "Paint Mask").button_pressed = false
			await _wait(1.0)
		"freezes":
			# Silent freeze sweep (editor-tools.md, "Finding silent freezes"): run under BERLENGA_FREEZE_WATCH, each edit a
			# designer makes in turn; the engine warns "Silent editor freeze" for any frame over 0.5 s with no progress shown.
			await _freeze_sweep(w)
		"keepout":
			var ex := WorldExclusion3D.new()
			ex.name = "KeepOut"
			ex.size = Vector2(24, 24)
			ex.fade = 2.0
			w.add_child(ex)
			ex.owner = w
			var p: Vector3 = _focus()
			ex.global_position = Vector3(p.x, w.get_node("Generator").get_height(p), p.z)
			_select(ex)
		"sculpt":
			var gen = w.get_node("Generator")
			var layer := TerrainSculptLayer3D.new()
			layer.name = "Sculpt"
			# The brush paints a new map over this rect (the tool needs one): 300 m round the view's focus.
			var f := _focus()
			layer.height_map_rect = Rect2(f.x - 150.0, f.z - 150.0, 300.0, 300.0)
			gen.add_child(layer)
			layer.owner = w
			_select(layer)
			await _wait(0.5)
			_find("Button", "Paint Mask").button_pressed = true
			await _wait(0.3)
			_choose(_operation_option(), args.get("op", "Add")) # Subtract digs a hollow: the touch-up fills it as a pond
			_spin_after("Value", float(args.get("raise", "4")))
			_spin_after("Radius", float(args.get("radius", "8")))
			_spin_after("Strength", 1.0)
			await _wait(0.3)
			for k in int(args.get("passes", "3")):
				var a := Vector2(float(args.get("ax", "0.25")), float(args.get("ay", "0.6")))
				var b := Vector2(float(args.get("bx", "0.75")), float(args.get("by", "0.5")))
				await _stroke(a, b, int(args.get("steps", "24")))
	await _wait(float(args.get("after", "6")))
	recording = false
	var img := get_viewport().get_texture().get_image()
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://shots"))
	img.save_png("res://shots/%s.png" % shot)
	print("SHOT ", shot, " ", img.get_size())
	# Let the selection change land while the scene is still open (its deferred signal errors once the scene is gone).
	_ei().get_selection().clear()
	await _wait(0.2)
	get_tree().quit()


var recording := false


# --record=<dir>: every --every-th frame of the editor window as <dir>/f0000.png and on, for a GIF (shots.sh gif).
func _record(dir: String) -> void:
	recording = true
	DirAccess.make_dir_recursive_absolute(dir)
	var every := int(args.get("every", "2"))
	var n := 0
	var k := 0
	while recording:
		await get_tree().process_frame
		k += 1
		if k % every == 0:
			get_viewport().get_texture().get_image().save_png("%s/f%04d.png" % [dir, n])
			n += 1


func _focus() -> Vector3:
	return Vector3(float(args.get("fx", "0")), 0, float(args.get("fz", "0")))


func _slot_option() -> OptionButton:
	var pb := _find("Button", "Paint Mask")
	return pb.get_parent().get_child(pb.get_index() + 1) as OptionButton


func _operation_option() -> OptionButton:
	var pb := _find("Button", "Paint Mask")
	return pb.get_parent().get_child(pb.get_index() + 3) as OptionButton


# Heights and plants round the middle, to choose the views (written to the editor's view state by shots.sh).
func _probe(w: Node) -> void:
	var gen = w.get_node("Generator")
	var veg = w.get_node("Vegetation")
	for z in range(-300, 301, 60):
		var row := ""
		for x in range(-300, 301, 60):
			var n := 0
			for i in 2:
				for p in veg.get_placements(i):
					if absf(p.x - x) < 30 and absf(p.z - z) < 30:
						n += 1
			row += "%6.0f/%-3d" % [gen.get_height(Vector3(x, 0, z)), n]
		print("PROBE z=%4d %s" % [z, row])


# What a level has and the bench leaves out: real trees (TreeGenerator), the CC0 ground, floor and stone scans
# (docs/bench/landscape/fetch_art.sh), a sun and a sky. Set at run time, never saved.
func _dress(w: Node) -> void:
	var art := ProjectSettings.globalize_path("res://art")
	var veg = w.get_node("Vegetation")
	var plants: bool = args.get("plants", "1") == "1"
	if not plants:
		# The ground alone (--plants=0): for the sculpt GIF, where the plants would hide the strokes.
		veg.visible = false
		w.get_node("Grass").visible = false
	if plants and DirAccess.dir_exists_absolute(art + "/trees_scans"):
		TreeGenerator.load_scan_set(art + "/trees_scans")
	if plants:
		# A still, as the landscape bench takes them: static trees, light far meshes, near leaves built one at a time.
		print("SHOT trees")
		tree_gen = TreeGenerator.new()
		tree_gen.preset = TreeGenerator.PRESET_BEECH
		tree_gen.seed = 11
		tree_gen.rigged = false
		tree_gen.light_far_meshes = true
		tree_gen.set_near_build_limit(1)
		tree_gen.near_leaf_range = 25.0
		var trees: PlantSpecies = tree_gen.make_species(true, 2)
		var shrubs: PlantSpecies = TreeGenerator.make_shrub_species(TreeGenerator.PRESET_HAZEL, TreeGenerator.SHRUB_MATURE, 2)
		veg.biome.species = [shrubs] if args.get("trees", "1") == "0" else [trees, shrubs]
		print("SHOT species ready")
	if DirAccess.dir_exists_absolute(art + "/terrain_layers"):
		var land = w.get_node("Landscape")
		print("SHOT ground scans ", land.material.load_scan_set(art + "/terrain_layers", PackedStringArray(), ""))
		print("SHOT floor scans ", ClassDB.class_call_static("VegetationField3D", "load_floor_scans", art + "/terrain_layers"))
		print("SHOT stone scans ", w.get_node("Rocks").load_scan_set(art + "/terrain_layers"))
	var sun := DirectionalLight3D.new()
	sun.name = "Sun"
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-38, 140, 0)
	w.add_child(sun)
	var env := WorldEnvironment.new()
	env.name = "Sky"
	var e := Environment.new()
	e.background_mode = Environment.BG_SKY
	e.sky = Sky.new()
	e.sky.sky_material = ProceduralSkyMaterial.new()
	e.tonemap_mode = Environment.TONE_MAPPER_AGX
	e.ssao_enabled = true
	env.environment = e
	w.add_child(env)
	if plants:
		veg.notify_density_mask_changed(Rect2()) # every tile again, with the new species
	print("SHOT dressed")
	await _wait(float(args.get("dress_wait", "20")))


# Debug (--watch_env): lists the lights and environments in the edited scene's tree and the view's environment, each second.
func _watch_env() -> void:
	var last := ""
	while true:
		await _wait(1.0)
		var root: Node = _ei().get_edited_scene_root()
		if root == null:
			continue
		var vp: Viewport = root.get_viewport()
		var s := "env=%s fallback=%s" % [vp.find_world_3d().environment, vp.find_world_3d().fallback_environment]
		for n in vp.find_children("*", "WorldEnvironment", true, false) + vp.find_children("*", "DirectionalLight3D", true, false):
			s += " | %s in %s" % [n.get_class(), n.get_viewport().name]
		if s != last:
			print("ENV ", Time.get_ticks_msec() / 1000, " ", s)
			last = s



func _freeze_step(name: String) -> void:
	print("FREEZE step ", name)
	await _wait(float(args.get("step_wait", "8")))


func _freeze_sweep(w: Node) -> void:
	var gen = w.get_node("Generator")
	var veg = w.get_node("Vegetation")
	var f := _focus()
	if args.has("world_size"):
		# A bigger world first (--world_size=4096): the stalls that grow with it show past the half second sooner.
		print("FREEZE step world size ", args["world_size"])
		gen.size = Vector2.ONE * float(args["world_size"])
		w.get_node("DataMap").size = float(args["world_size"])
		await _freeze_step("after world size")
		while not gen.has_result():
			await _wait(1.0)
	print("FREEZE step generator property (seed)")
	gen.seed = gen.seed + 1
	await _freeze_step("after seed")
	print("FREEZE step paint density mask")
	veg.density_mask_rect = Rect2(f.x - 150.0, f.z - 150.0, 300.0, 300.0)
	_select(veg)
	await _wait(0.5)
	_find("Button", "Paint Mask").button_pressed = true
	await _wait(0.3)
	_choose(_slot_option(), "density_mask")
	_spin_after("Value", 0.0)
	_spin_after("Radius", 8.0)
	await _stroke(Vector2(0.3, 0.6), Vector2(0.7, 0.55))
	_find("Button", "Paint Mask").button_pressed = false
	await _freeze_step("after paint")
	print("FREEZE step sculpt")
	var layer := TerrainSculptLayer3D.new()
	layer.name = "Sculpt"
	layer.height_map_rect = Rect2(f.x - 150.0, f.z - 150.0, 300.0, 300.0)
	gen.add_child(layer)
	layer.owner = w
	_select(layer)
	await _wait(0.5)
	_find("Button", "Paint Mask").button_pressed = true
	await _wait(0.3)
	_spin_after("Value", 4.0)
	_spin_after("Radius", 8.0)
	await _stroke(Vector2(0.3, 0.6), Vector2(0.7, 0.5))
	_find("Button", "Paint Mask").button_pressed = false
	await _freeze_step("after sculpt")
	print("FREEZE step river")
	var rv := TerrainRiver3D.new()
	rv.name = "River"
	rv.curve = Curve3D.new()
	gen.add_child(rv)
	rv.owner = w
	_select(rv)
	for xz in [Vector2(270, -90), Vector2(150, -120), Vector2(60, -150)]:
		rv.curve.add_point(Vector3(xz.x, gen.get_height(Vector3(xz.x, 0, xz.y)), xz.y))
		await _wait(3.0)
	await _freeze_step("after river")
	print("FREEZE step keep-out")
	var ex := WorldExclusion3D.new()
	ex.name = "KeepOut"
	ex.size = Vector2(24, 24)
	w.add_child(ex)
	ex.owner = w
	ex.global_position = Vector3(f.x, gen.get_height(f), f.z)
	_select(ex)
	await _wait(1.0)
	ex.global_position += Vector3(10, 0, 0)
	await _freeze_step("after keep-out")
	print("FREEZE step populate")
	veg.populate()
	await _freeze_step("after populate")
	print("FREEZE step data map bake")
	w.get_node("DataMap").bake()
	await _freeze_step("after data map bake")
	print("FREEZE step grass rebuild")
	w.get_node("Grass").rebuild()
	await _freeze_step("after grass")
	if w.get_node_or_null("Rocks"):
		print("FREEZE step rocks rebuild")
		w.get_node("Rocks").rebuild()
		await _freeze_step("after rocks")
	print("FREEZE step rocks property (seed)")
	w.get_node("Rocks").seed = 5
	await _freeze_step("after rocks seed")
	print("FREEZE step grass property (density)")
	w.get_node("Grass").density = 0.7
	await _freeze_step("after grass density")
	print("FREEZE step data map property (resolution)")
	var dm = w.get_node("DataMap")
	dm.resolution = dm.resolution * 2
	await _freeze_step("after data map resolution")
	print("FREEZE step weather node")
	var weather: Node3D = ClassDB.instantiate("WeatherMap3D")
	weather.name = "Weather"
	w.add_child(weather)
	weather.owner = w
	weather.set("cloud_cover", 0.5)
	await _freeze_step("after weather")
	print("FREEZE step biome species edit")
	veg.biome.species[1].spacing = 2.5
	veg.biome.emit_changed()
	await _freeze_step("after species edit")
	print("FREEZE step world map")
	var views: Array = _ei().get_base_control().find_children("*", "WorldMapView", true, false)
	if views.size() > 0:
		views[0].show_panel()
	await _freeze_step("after map")
	print("FREEZE step undo sculpt")
	var ur = EditorInterface.get_editor_undo_redo()
	ur.get_history_undo_redo(ur.get_object_history_id(layer)).undo()
	await _freeze_step("after undo")
	print("FREEZE step generator property (size 2048)")
	gen.size = Vector2(2048, 2048)
	await _freeze_step("after size")
	print("FREEZE sweep done")
