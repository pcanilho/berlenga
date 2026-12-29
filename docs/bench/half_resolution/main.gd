extends Node3D
# Blended surfaces of render_mode half_resolution (docs/ideas/half-resolution-blended.md), Mobile: the picture against the
# same one with every pixel shaded, behind thin poles, through a ball, on odd sizes, under MSAA, dynamic resolution, soft
# edges and added light; the pass runs only in frames with such a surface.
#   --test      checks; exits 1 on a failure, "HALFRES_RESULT PASS" on success
#   --measure   the cost of 40 soft cards at every pixel, and at half of them each way (issue #1313)
#   --shots=DIR also saves the pictures

const CARDS := 24
const SETTING := "rendering/shading/half_resolution/enabled"


class Errors extends Logger:
	var count := 0
	var first := ""

	func _log_error(function: String, file: String, line: int, code: String, rationale: String, _editor_notify: bool, error_type: int, _script_backtraces: Array[ScriptBacktrace]) -> void:
		if error_type == ERROR_TYPE_WARNING:
			return
		if count == 0:
			first = "%s:%d %s: %s %s" % [file, line, function, code, rationale]
		count += 1


var errors := Errors.new()
var failed := false
var shots := ""
var cards := Node3D.new()
var solid := Node3D.new()
var smoke := StandardMaterial3D.new()
var fire := StandardMaterial3D.new()


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	for arg in args:
		if arg.begins_with("--shots="):
			shots = arg.trim_prefix("--shots=")
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.25, 0.4, 0.7)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.5, 0.6)
	var camera := Camera3D.new()
	camera.environment = env
	camera.position = Vector3(0, 0, 6)
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, -50, 0)
	add_child(sun)
	add_child(cards)
	for look: StandardMaterial3D in [smoke, fire]:
		look.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		look.cull_mode = BaseMaterial3D.CULL_DISABLED
		look.albedo_texture = _soft()
		look.half_resolution = true
	if "--measure" in args:
		await _measure()
		get_tree().quit()
		return
	_make_solid()
	add_child(solid)
	smoke.albedo_color = Color(1, 1, 1, 0.12)
	fire.albedo_color = Color(1.0, 0.45, 0.1, 0.5)
	fire.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	fire.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	for i in CARDS:
		_card(smoke, Vector3(sin(i * 2.4), cos(i * 1.7) * 0.5, 1.0 - 0.1 * i), 3.0)
	_card(fire, Vector3(-1.5, -0.4, 0.5), 1.6)
	await _test()
	print("HALFRES_RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func _soft(premultiplied := false) -> GradientTexture2D:
	var soft := GradientTexture2D.new()
	soft.fill = GradientTexture2D.FILL_RADIAL
	soft.fill_from = Vector2(0.5, 0.5)
	soft.gradient = Gradient.new()
	soft.gradient.set_color(0, Color.WHITE)
	soft.gradient.set_color(1, Color(0, 0, 0, 0) if premultiplied else Color(1, 1, 1, 0))
	return soft


func _card(look: Material, at: Vector3, size: float) -> MeshInstance3D:
	var card := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(size, size)
	card.mesh = quad
	card.material_override = look
	card.position = at
	cards.add_child(card)
	return card


func _solid(mesh: Mesh, at: Vector3, color: Color) -> void:
	var body := MeshInstance3D.new()
	body.mesh = mesh
	body.position = at
	var paint := StandardMaterial3D.new()
	paint.albedo_color = color
	paint.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	body.material_override = paint
	solid.add_child(body)


# Dark poles, one to four pixels wide, before the smoke; a ball in the middle of it; a wall behind its right half.
func _make_solid() -> void:
	for i in 12:
		var pole := BoxMesh.new()
		pole.size = Vector3(0.012 + 0.006 * (i % 4), 5.0, 0.01)
		_solid(pole, Vector3(-2.2 + i * 0.4, 0, 2.5), Color(0.02, 0.02, 0.02))
	var ball := SphereMesh.new()
	ball.radius = 0.7
	ball.height = 1.4
	_solid(ball, Vector3(0.6, 0, 0.2), Color(0.5, 0.1, 0.1))
	var wall := BoxMesh.new()
	wall.size = Vector3(3, 1.5, 0.1)
	_solid(wall, Vector3(1.5, -0.5, -3), Color(0.1, 0.3, 0.1))


func _test() -> void:
	RenderingServer.set_frame_profiling_enabled(true)
	OS.add_logger(errors)
	var view := get_viewport()
	# The setting in play: both kinds of pipelines are there, so no draw waits for one.
	await _frames(10)
	var built := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)
	for on: bool in [false, true]:
		ProjectSettings.set_setting(SETTING, on)
		await _frames(6)
		var now := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)
		_check(now == built, "the setting turned %s: %d pipelines waited for" % ["on" if on else "off", now - built])
		built = now
	await _compare("plain")
	var camera := view.get_camera_3d()
	camera.set_orthogonal(6.0, 0.05, 4000.0)
	await _compare("orthographic")
	camera.set_perspective(75.0, 0.05, 4000.0)
	await _size(Vector2i(321, 183))
	await _compare("odd size")
	view.msaa_3d = Viewport.MSAA_4X
	await _compare("msaa", 100) # The depth copy holds one of an edge pixel's four samples.
	view.msaa_3d = Viewport.MSAA_DISABLED
	view.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	view.scaling_3d_scale = 0.77
	await _compare("scaled")
	view.scaling_3d_scale = 1.0
	await _size(Vector2i(320, 180))
	smoke.proximity_fade_enabled = true
	smoke.proximity_fade_distance = 0.5
	await _compare("soft edges")
	smoke.proximity_fade_enabled = false
	smoke.blend_mode = BaseMaterial3D.BLEND_MODE_PREMULT_ALPHA
	smoke.albedo_texture = _soft(true)
	smoke.albedo_color = Color(0.12, 0.12, 0.12, 0.12)
	await _compare("premultiplied")
	smoke.blend_mode = BaseMaterial3D.BLEND_MODE_MIX

	# A surface with depth of its own can't be drawn so, whatever it asks for.
	smoke.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_ALWAYS
	fire.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_ALWAYS
	await _frames(4)
	_check(not _drawn(), "surfaces that write depth stay at every pixel")
	smoke.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_OPAQUE_ONLY
	fire.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_OPAQUE_ONLY
	await _frames(4)
	_check(_drawn(), "and come back to half of them")
	cards.visible = false
	await _frames(6)
	_check(not _drawn(), "no such surface in view: no pass")
	cards.visible = true
	ProjectSettings.set_setting(SETTING, false)
	view.transparent_bg = true # Added light then shows in the alpha too.
	view.get_camera_3d().environment.background_mode = Environment.BG_CLEAR_COLOR
	await _frames(4)
	_check(not _drawn(), "the setting off: no pass")
	var off := view.get_texture().get_image()
	smoke.half_resolution = false
	fire.half_resolution = false
	await _frames(4)
	var never := view.get_texture().get_image()
	_check(off.get_data() == never.get_data(), "and the picture of a material that never asked")
	ProjectSettings.set_setting(SETTING, true)
	OS.remove_logger(errors)
	_check(errors.count == 0, "no error: %d %s" % [errors.count, errors.first])


# The picture at half resolution against every pixel's: on average at most 15% of what the smoke changes apart, and more than 40 apart in at
# most one pixel of `share` (where several edges meet, none of the four half-size pixels may be at a pixel's depth).
func _compare(what: String, share := 500) -> void:
	ProjectSettings.set_setting(SETTING, false)
	await _frames(4)
	_check(not _drawn(), "%s: every pixel first" % what)
	var full := get_viewport().get_texture().get_image()
	ProjectSettings.set_setting(SETTING, true)
	await _frames(4)
	var drawn: int = _count("half_resolution_drawn")
	_check(_drawn() and drawn == CARDS + 1, "%s: %d surfaces at half resolution" % [what, drawn])
	var half := get_viewport().get_texture().get_image()
	cards.visible = false
	await _frames(4)
	var none := get_viewport().get_texture().get_image()
	cards.visible = true
	full.convert(Image.FORMAT_RGB8)
	half.convert(Image.FORMAT_RGB8)
	none.convert(Image.FORMAT_RGB8)
	if shots != "":
		full.save_png(shots.path_join(what.replace(" ", "_") + "_full.png"))
		half.save_png(shots.path_join(what.replace(" ", "_") + "_half.png"))
	var a := full.get_data()
	var b := half.get_data()
	var c := none.get_data()
	var sum := 0
	var worst := 0
	var at := 0
	var smoke_sum := 0
	var far := {}
	for i in a.size():
		var gap := absi(a[i] - b[i])
		sum += gap
		smoke_sum += absi(a[i] - c[i])
		if gap > 40:
			far[i / 3] = true
		if gap > worst:
			worst = gap
			at = i / 3
	var off := float(sum) / a.size()
	_check(smoke_sum > a.size() * 2, "%s: the smoke is in the picture (%.1f of 255)" % [what, float(smoke_sum) / a.size()])
	var pixels := full.get_width() * full.get_height()
	_check(off <= 0.15 * smoke_sum / a.size() and far.size() <= pixels / share, "%s: %.2f of 255 apart, %d of %d pixels by over 40, at most %d (at %d, %d)" % [what, off, far.size(), pixels, worst, at % full.get_width(), at / full.get_width()])


func _measure() -> void:
	var view := get_viewport()
	await _size(Vector2i(1280, 720))
	RenderingServer.viewport_set_measure_render_time(view.get_viewport_rid(), true)
	smoke.albedo_color = Color(1, 1, 1, 0.1)
	for i in 40:
		_card(smoke, Vector3(sin(i * 2.4), cos(i * 1.7) * 0.5, -0.05 * i), 6.0)
	for on: bool in [false, true, false, true]:
		ProjectSettings.set_setting(SETTING, on)
		cards.visible = true
		var with := await _gpu()
		cards.visible = false
		var without := await _gpu()
		print("HALFRES_MEASURE %s: 40 cards %.2f ms (frame without them %.2f)" % ["half " if on else "every", with - without, without])


func _gpu() -> float:
	await _frames(20)
	var all: Array[float] = []
	for i in 15:
		await _frames(1)
		all.append(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
	all.sort()
	return all[7]


func _size(size: Vector2i) -> void:
	get_window().size = size
	await _frames(4)


func _frames(count: int) -> void:
	for i in count:
		await RenderingServer.frame_post_draw


func _count(what: String) -> int:
	return RenderingServer.get_perf_feature_counters().get(what, -1)


func _drawn() -> bool:
	var device := RenderingServer.get_rendering_device()
	for i in device.get_captured_timestamps_count():
		if "Half Resolution" in device.get_captured_timestamp_name(i):
			return true
	return false


func _check(ok: bool, what: String) -> void:
	print("HALFRES ", "ok   " if ok else "FAIL ", what)
	failed = failed or not ok
