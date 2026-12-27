extends "res://phone_scene.gd"
# Does a shader's length alone slow a phone down? Qualcomm's guide counts 2,000 instructions as one filling of the cache a
# shader runs from (Adreno, spec sheets), and the sea and the weather sky have 50,000 to 200,000. Every variant here does
# the same work for a pixel, 512 blocks of 128 calculations; only the number of DIFFERENT blocks it goes through differs,
# so any difference in time is the price of fetching the program. One line each: "CODE_SIZE".
#   loop N      goes round N blocks 512 / N times (one block is about 1 KB of program)
#   dead        round 8 blocks, with 504 more in a branch that is never taken: does code that never runs cost anything?
#   wide        round 8 blocks while 40 vec4 are kept for later: fewer pixels fit in flight at the same time
#   reads       round 8 blocks with 64 texture reads, narrow and wide: what waiting for memory costs with few in flight

const WORK := 512
const SIZE := Vector2i(512, 256)

var _view: SubViewport
var _rect: ColorRect
var _noise: Texture2D


func _ready() -> void:
	if not stage("code_size", 0.0):
		return
	_view = SubViewport.new()
	_view.size = SIZE
	_view.disable_3d = true
	_view.render_target_update_mode = SubViewport.UPDATE_DISABLED
	add_child(_view)
	RenderingServer.viewport_set_measure_render_time(_view.get_viewport_rid(), true)
	_rect = ColorRect.new()
	_rect.size = SIZE
	_view.add_child(_rect)
	var image := Image.create_empty(256, 256, false, Image.FORMAT_RGBA8)
	for y in 256:
		for x in 256:
			image.set_pixel(x, y, Color(randf(), randf(), randf(), randf()))
	_noise = ImageTexture.create_from_image(image)

	for blocks in [8, 1, 2, 4, 8, 12, 16, 24, 32, 64]:
		await _time("loop %d" % blocks, _code(blocks), blocks)
	await _time("wide", _code(8, 0, 40), 8)
	await _time("reads", _code(8, 0, 0, true), 8)
	await _time("reads wide", _code(8, 0, 40, true), 8)
	await _time("dead", _code(8, 504), 8)
	for blocks in [128, 256, 512]: # last, since a phone may take a second for them
		await _time("loop %d" % blocks, _code(blocks), blocks)
	await _time("loop 8 again", _code(8), 8)
	check(true, "every length drawn")
	finish()


# Sixteen steps of two vec4 calculations each, every one fed by the last: nothing for a compiler to share or drop.
func _block(p_index: int, p_reads: bool) -> String:
	var s := ""
	for i in 16:
		var a := (p_index + i) % 8
		var b := (p_index * 3 + i * 5 + 1) % 8
		s += "v = v * k[%d] + v.%s * k[%d];\n" % [a, ["yzwx", "zwxy", "wxyz"][(p_index + i) % 3], b]
	if p_reads:
		s += "v += textureLod(noise, v.xy, 0.0) * 0.01;\n"
	return s


func _code(p_blocks: int, p_dead := 0, p_kept := 0, p_reads := false) -> String:
	var s := "shader_type canvas_item;\nrender_mode unshaded;\nuniform vec4 k[8];\nuniform int rounds;\nuniform float never;\n"
	s += "uniform sampler2D noise : repeat_enable, filter_nearest;\nvoid fragment() {\nvec4 v = vec4(UV, UV.yx + 0.5);\n"
	for i in p_kept:
		s += "vec4 h%d = fract(v.%s * %f + k[%d]);\n" % [i, ["xyzw", "yzwx", "zwxy", "wxyz"][i % 4], 1.37 + i, i % 8]
	s += "for (int r = 0; r < rounds; r++) {\n"
	for i in p_blocks:
		s += _block(i, p_reads)
	if p_dead > 0:
		s += "if (never > 0.5) {\n"
		for i in p_dead:
			s += _block(i + p_blocks, false)
		s += "}\n"
	# Changed in the loop too, so that they must stay in registers.
	for i in p_kept:
		s += "h%d.%s += v.%s;\n" % [i, "xyzw"[i % 4], "wxyz"[i % 4]]
	s += "}\n"
	for i in p_kept:
		s += "v = v * 0.5 + h%d * k[%d];\n" % [i, i % 8]
	return s + "COLOR = vec4(fract(v.xyz), 1.0);\n}\n"


func _time(p_name: String, p_code: String, p_blocks: int) -> void:
	print("CODE_SIZE %s: begins" % p_name)
	var shader := Shader.new()
	shader.code = p_code
	var m := ShaderMaterial.new()
	m.shader = shader
	var k := PackedVector4Array()
	for i in 8:
		k.append(Vector4(0.51 + i * 0.01, 0.52 - i * 0.012, 0.49 + i * 0.007, 0.5 - i * 0.004))
	m.set_shader_parameter("k", k)
	m.set_shader_parameter("rounds", WORK / p_blocks)
	m.set_shader_parameter("never", 0.0)
	m.set_shader_parameter("noise", _noise)
	_rect.material = m
	var began := Time.get_ticks_msec()
	_view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	await RenderingServer.frame_post_draw
	var first := Time.get_ticks_msec() - began
	var all := []
	for i in 60:
		await RenderingServer.frame_post_draw
		if i >= 20: # the clock has risen and the times are this shader's
			all.append(RenderingServer.viewport_get_measured_render_time_gpu(_view.get_viewport_rid()))
	_view.render_target_update_mode = SubViewport.UPDATE_DISABLED
	all.sort()
	var ms: float = all[all.size() / 2]
	print("CODE_SIZE %s: first frame %d ms, GPU median %.3f ms, longest %.3f ms, %.1f ns a pixel" % [p_name, first, ms, all[-1], ms * 1e6 / (SIZE.x * SIZE.y)])
	number(p_name.replace(" ", "_"), snappedf(ms, 0.001))
