class_name SSAOCheck
extends Node
## Does ambient occlusion show with MSAA on this phone? Draws one still corner in a small world of its own, with ambient
## occlusion off and on at each MSAA setting, and compares the crease's brightness. Takes a few seconds.

const SIZE := Vector2i(960, 540)
## Frames with no shader compiling before the picture is read: the timings arrive a few frames late.
const SETTLE_FRAMES := 12
const FRAME_LIMIT := 600
const TIMED_FRAMES := 20
const MSAA := {
	"no MSAA": Viewport.MSAA_DISABLED,
	"2x MSAA": Viewport.MSAA_2X,
	"4x MSAA": Viewport.MSAA_4X,
}
## The crease must lose this share of its brightness to count as occluded.
const DARKER := 0.1

var intensity := 4.0
## A folder for the pictures, or nothing.
var save_pictures := ""
## MSAA setting to {crease: float, open: float, ms: float}: brightness with ambient occlusion as a share of that
## without, in the crease and on the open floor, and what it adds to the graphics chip's time.
var measured := {}

var _viewport: SubViewport
var _environment: Environment


func run() -> void:
	_build()
	for title: String in MSAA:
		_viewport.msaa_3d = MSAA[title]
		var off := await _draw(false, title)
		var on := await _draw(true, title)
		measured[title] = {
			crease = on.crease / maxf(off.crease, 0.001),
			open = on.open / maxf(off.open, 0.001),
			ms = on.ms - off.ms,
		}
	_viewport.queue_free()


func works() -> bool:
	return measured.values().all(func(m: Dictionary) -> bool: return m.crease < 1.0 - DARKER and m.crease < m.open - DARKER)


func to_text() -> String:
	var text := "\nAmbient occlusion: %s\n" % ("shows at every MSAA setting" if works() else "MISSING where the crease is near 100%")
	text += "%-12s%8s%8s%9s\n" % ["", "crease", "open", "GPU ms"]
	for title: String in measured:
		var m: Dictionary = measured[title]
		var ms := "%.2f" % m.ms if m.ms > 0.0 else "-"
		text += "%-12s%7d%%%7d%%%9s\n" % [title, roundi(m.crease * 100.0), roundi(m.open * 100.0), ms]
	return text


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.own_world_3d = true
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	RenderingServer.viewport_set_measure_render_time(_viewport.get_viewport_rid(), true)

	# Ambient light alone, which is what ambient occlusion darkens.
	_environment = Environment.new()
	_environment.background_mode = Environment.BG_COLOR
	_environment.background_color = Color.BLACK
	_environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	_environment.ambient_light_color = Color.WHITE
	_environment.ambient_light_energy = 0.5
	_environment.ssao_radius = 1.0
	_environment.ssao_intensity = intensity
	var world := WorldEnvironment.new()
	world.environment = _environment
	_viewport.add_child(world)

	_add_box(Vector3(12, 1, 12), Vector3(0, -0.5, 0)) # The floor.
	_add_box(Vector3(12, 4, 1), Vector3(0, 2, -2.5)) # A wall; the crease runs along z = -2.
	var camera := Camera3D.new()
	_viewport.add_child(camera)
	camera.look_at_from_position(Vector3(0, 3, 4), Vector3(0, 0, -1))
	camera.make_current()


func _add_box(size: Vector3, at: Vector3) -> void:
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.mesh.size = size
	box.position = at
	_viewport.add_child(box)


func _draw(occluded: bool, title: String) -> Dictionary:
	_environment.ssao_enabled = occluded
	var still := 0
	var frames := 0
	while still < SETTLE_FRAMES and frames < FRAME_LIMIT:
		await RenderingServer.frame_post_draw
		var compiling := RenderingServer.get_rendering_not_ready_reasons() & RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
		still = 0 if compiling else still + 1
		frames += 1
	var ms := PackedFloat32Array()
	for i in TIMED_FRAMES:
		await RenderingServer.frame_post_draw
		ms.append(RenderingServer.viewport_get_measured_render_time_gpu(_viewport.get_viewport_rid()))
	var picture := _viewport.get_texture().get_image()
	if save_pictures:
		picture.save_png(save_pictures.path_join("%s %s.png" % [title, "on" if occluded else "off"]))
	return {
		crease = _brightness(picture, Vector3(0, 0, -1.9)),
		open = _brightness(picture, Vector3(0, 0, 1)),
		ms = Array(ms).min(), # The rest of the app shares the chip.
	}


## The mean of a strip as wide as a tenth of the picture, since occlusion is sampled with noise.
func _brightness(picture: Image, at: Vector3) -> float:
	var centre := Vector2i(_viewport.get_camera_3d().unproject_position(at))
	var sum := 0.0
	var reach := SIZE.x / 20
	for x in range(-reach, reach):
		sum += picture.get_pixel(centre.x + x, centre.y).srgb_to_linear().get_luminance()
	return sum / (reach * 2)
