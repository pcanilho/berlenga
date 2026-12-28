# Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).
# Changes Viewport.vrs_mode while frames are drawn: from the project's own mode to off, a texture that asks for 2x2
# everywhere, off, the texture again and back, with one sample and with MSAA, with a pass that reads the screen and with
# one that ends in the tonemapper's subpass. A device without shading rates has to go on drawing at the full rate, also
# one whose density map takes subsampled images only (Mali-G68).
#
# Prints a line per step, then "PHONE_SCENE vrs_modes PASS". A device lost or a crash ends it before that line.
# Arguments (after --): --frames=N  frames per step (default 30)
extends Node3D

const MODES := {"disabled": Viewport.VRS_DISABLED, "texture": Viewport.VRS_TEXTURE}
const STEPS: PackedStringArray = ["project", "disabled", "texture", "disabled", "texture", "project"]
const LOOKS: PackedStringArray = ["plain", "msaa", "screen"]

var _frames := 30
var _frame := 0
var _step := 0
var _project_mode: Viewport.VRSMode
var _reader: MeshInstance3D


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--frames="):
			_frames = maxi(a.get_slice("=", 1).to_int(), 2)
	_project_mode = get_viewport().vrs_mode
	var rate := Image.create_empty(16, 16, false, Image.FORMAT_RGBA8)
	rate.fill(Color8(85, 85, 0)) # 2x2, see Viewport.vrs_texture.
	get_viewport().vrs_texture = ImageTexture.create_from_image(rate)
	get_viewport().vrs_update_mode = Viewport.VRS_UPDATE_ALWAYS

	var camera := Camera3D.new()
	camera.position = Vector3(0.0, 1.5, 4.0)
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45.0, -35.0, 0.0)
	add_child(sun)
	for i in 5:
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.position = Vector3(1.5 * i - 3.0, 1.0, -1.0)
		add_child(box)
	_reader = MeshInstance3D.new()
	_reader.mesh = QuadMesh.new()
	_reader.position = Vector3(0.0, 1.4, 1.5)
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = "shader_type spatial;\nuniform sampler2D screen : hint_screen_texture;\nvoid fragment() {\n\tALBEDO = texture(screen, SCREEN_UV).bgr;\n}\n"
	_reader.material_override = material
	add_child(_reader)
	print("VRS_MODES %s, %s, project mode %d" % [RenderingServer.get_video_adapter_name(), RenderingServer.get_current_rendering_method(), _project_mode])
	_apply()


func _apply() -> void:
	var look := LOOKS[_step / STEPS.size()]
	var mode := STEPS[_step % STEPS.size()]
	_reader.visible = look == "screen"
	get_viewport().msaa_3d = Viewport.MSAA_4X if look == "msaa" else Viewport.MSAA_DISABLED
	get_viewport().vrs_mode = MODES.get(mode, _project_mode)
	print("VRS_MODES %s %s" % [look, mode])


func _process(_delta: float) -> void:
	_frame += 1
	if _frame < _frames:
		return
	_frame = 0
	_step += 1
	if _step == STEPS.size() * LOOKS.size():
		print("PHONE_SCENE vrs_modes PASS")
		get_tree().quit()
		return
	_apply()
