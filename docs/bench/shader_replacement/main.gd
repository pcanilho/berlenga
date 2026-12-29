extends Node3D
# Shaders that change during play (docs/ideas/pipeline-precompilation.md, "Shaders that change during play"):
# ShaderMaterial.set_shader_when_ready() and Shader.set_code_when_ready() keep the old shader on screen until the new
# one can be drawn without waiting. Every frame of the change is read back: it shows the old picture or the new one,
# never neither, and no frame takes as long as the same change made at once. RenderingServer.shader_prepare_for_mesh()
# does the same for something that is not on screen yet: its owner shows it when told.
#   --pt   path traced
# Exits 1 on a failure; "SHADERSWAP_RESULT PASS" on success.

const SIZE := 96
const OLD := Color(0.9, 0.1, 0.1)
const NEW := Color(0.1, 0.1, 0.9)
const OTHER := Color(0.1, 0.8, 0.1)

var pt := false
var failed := false
var on_cpu := RenderingServer.get_video_adapter_type() == RenderingDevice.DEVICE_TYPE_CPU
var cam: Camera3D
var body: MeshInstance3D
var body2: MeshInstance3D
var nonce := Time.get_ticks_usec() # In every shader: nothing comes from the disk cache.


func _ready() -> void:
	pt = "--pt" in OS.get_cmdline_user_args()
	get_window().size = Vector2i(SIZE * 2, SIZE)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	if pt:
		env.pathtracing_enabled = true
	cam = Camera3D.new()
	cam.environment = env
	cam.position = Vector3(0, 0, 3)
	add_child(cam)
	body = _body(-1.0)
	body2 = _body(1.0)
	_run()


func _body(x: float) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = SphereMesh.new()
	m.mesh.radius = 0.8
	m.mesh.height = 1.6
	m.position.x = x * 1.4
	add_child(m)
	return m


# Glows in its colour whatever the light. A long one takes a while to compile; p_long lines, all different.
func _code(c: Color, long: int) -> String:
	nonce += 1
	var s := "shader_type spatial;\nuniform float gain = 1.0;\nuniform sampler2D tint : source_color, hint_default_white;\nfloat f(vec3 p) {\n\tfloat v = %f;\n" % (float(nonce % 100000) * 0.001)
	for i in long:
		s += "\tv += sin(p.x * %d.%d + v) * cos(p.%s * %d.5 - v * 0.%d);\n" % [i + 1, i % 9, "xyz"[i % 3], i * 7 % 31, i % 9 + 1]
	s += "\treturn v;\n}\nvoid fragment() {\n\tALBEDO = vec3(0.0);\n\tEMISSION = vec3(%f, %f, %f) * gain * texture(tint, UV).rgb + vec3(f(VERTEX) * 1e-7);\n}\n" % [c.r, c.g, c.b]
	return s


func _shader(c: Color, long: int) -> Shader:
	var s := Shader.new()
	s.code = _code(c, long)
	return s


func _check(ok: bool, what: String) -> void:
	print("  %s %s" % ["PASS" if ok else "FAIL", what])
	failed = failed or not ok


# Which of the colours a body shows: its channel stands out. -1: none.
func _seen(which: int) -> int:
	var img := get_viewport().get_texture().get_image()
	var c := img.get_pixel(int(img.get_width() * (0.27 if which == 0 else 0.73)), img.get_height() / 2)
	if maxf(c.r, maxf(c.g, c.b)) < 0.05:
		return -1
	return 0 if c.r > c.g and c.r > c.b else (1 if c.g > c.b else 2)


func _settle(frames := 8) -> void:
	for i in frames:
		await RenderingServer.frame_post_draw
	for i in 20000:
		var reasons := RenderingServer.get_rendering_not_ready_reasons()
		if reasons == 0:
			break
		await RenderingServer.frame_post_draw
	for i in frames:
		await RenderingServer.frame_post_draw


# Draws until the body shows p_to (or the time is up): the longest frame, and every colour seen on the way. A software
# GPU (lavapipe) turns a pipeline into machine code at its first draw, whatever was compiled ahead, so there the frame
# that first shows the new shader is told apart ("first").
func _watch(which: int, to: int, seconds := 900.0) -> Dictionary:
	var longest := 0.0
	var first := 0.0
	var seen := {}
	var frames := 0
	var start := Time.get_ticks_msec()
	var last := Time.get_ticks_usec()
	while Time.get_ticks_msec() - start < seconds * 1000.0:
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		var took := (now - last) / 1000.0
		var s := _seen(which)
		if s == to:
			first = took
		else:
			longest = maxf(longest, took)
		last = Time.get_ticks_usec()
		seen[s] = true
		frames += 1
		if s == to:
			break
	return { "longest": longest, "first": first, "seen": seen.keys(), "frames": frames, "ms": Time.get_ticks_msec() - start }


func _run() -> void:
	var long := 30 if pt else 260 # A software GPU takes minutes over a long one in the path tracer.
	var mat := ShaderMaterial.new()
	mat.shader = _shader(OLD, 1)
	var mat2: ShaderMaterial = mat.duplicate()
	body.material_override = mat
	body2.material_override = mat2
	await _settle()
	_check(_seen(0) == 0 and _seen(1) == 0, "both bodies start in the old colour")

	var stall := INF
	if not (pt and on_cpu): # A software GPU takes minutes over each path traced pipeline.
		print("at once")
		mat.shader = _shader(NEW, long)
		var at_once: Dictionary = await _watch(0, 2)
		stall = maxf(at_once["longest"], at_once["first"])
		print("  longest frame %.0f ms, %d frames" % [stall, at_once["frames"]])
		await _settle()

	print("ShaderMaterial.set_shader_when_ready()")
	mat.shader = _shader(OLD, 1)
	await _settle()
	var next := _shader(NEW, long)
	var old := mat.shader
	mat.set_shader_when_ready(next)
	_check(mat.shader == old, "the old shader stays the material's until then")
	await RenderingServer.frame_post_draw
	_check(RenderingServer.get_rendering_not_ready_reasons() != 0, "the renderer says it is not ready meanwhile")
	var w: Dictionary = await _watch(0, 2)
	print("  longest frame %.0f ms, the first with the new shader %.0f ms, %d frames, %d ms until the change" % [w["longest"], w["first"], w["frames"], w["ms"]])
	_check(w["seen"].back() == 2 and mat.shader == next, "the new shader is drawn in the end")
	_check(not -1 in w["seen"] and not 1 in w["seen"], "every frame shows the old picture or the new one")
	if stall != INF:
		_check(maxf(w["longest"], 0.0 if on_cpu else w["first"]) < stall * 0.5, "no frame waits for the compile (under half of the change at once)")

	print("set_shader_when_ready() again while the first one compiles")
	mat.shader = _shader(OLD, 1)
	await _settle()
	# Several long ones, so that some are still compiling when they are dropped, whatever the machine. Each its own
	# code: the shader cache would hand over one that is already compiled.
	for i in 4:
		mat.set_shader_when_ready(_shader(NEW, long * 8 + i))
		await get_tree().create_timer(0.05).timeout
	var wanted := _shader(OTHER, 1)
	mat.set_shader_when_ready(wanted)
	w = await _watch(0, 1)
	print("  longest frame %.0f ms, the first with the new shader %.0f ms, %d frames" % [w["longest"], w["first"], w["frames"]])
	_check(w["seen"].back() == 1 and mat.shader == wanted and not 2 in w["seen"], "only the last one is drawn")
	if stall != INF:
		_check(w["longest"] < stall * 0.2, "no frame waits for the dropped ones' compiles")

	print("set_shader() while another compiles")
	mat.shader = _shader(OLD, 1) # Freed by the set_shader() below: the pending one has nothing left to replace.
	await _settle()
	mat.set_shader_when_ready(_shader(NEW, long * 8 + 5))
	await get_tree().create_timer(0.05).timeout
	mat.shader = wanted
	w = await _watch(0, 1)
	# On past the first picture: the dropped one is let go of a few frames later.
	var until := Time.get_ticks_msec() + 4000
	var worst := 0.0
	var frame_from := Time.get_ticks_usec()
	while Time.get_ticks_msec() < until:
		await get_tree().process_frame
		worst = maxf(worst, (Time.get_ticks_usec() - frame_from) / 1000.0)
		frame_from = Time.get_ticks_usec()
	print("  longest frame %.0f ms" % worst)
	_check(mat.shader == wanted and _seen(0) == 1, "the one that was set stays")
	if stall != INF:
		_check(worst < stall * 0.2, "no frame waits for the dropped one's compiles")

	print("Shader.set_code_when_ready(), two materials")
	var shared := _shader(OLD, 1)
	var white := GradientTexture2D.new()
	mat.shader = shared
	mat2.shader = shared
	mat2.set_shader_parameter("gain", 0.4)
	shared.set_default_texture_parameter("tint", white)
	white.gradient = Gradient.new()
	white.gradient.colors = PackedColorArray([Color.WHITE, Color.WHITE])
	await _settle()
	var code := _code(NEW, long)
	shared.set_code_when_ready(code)
	_check(shared.code != code, "the old code stays the shader's until then")
	w = await _watch(0, 2)
	print("  longest frame %.0f ms, the first with the new shader %.0f ms, %d frames, %d ms until the change" % [w["longest"], w["first"], w["frames"], w["ms"]])
	_check(w["seen"].back() == 2 and shared.code == code, "the new code is drawn in the end")
	_check(not -1 in w["seen"] and not 1 in w["seen"], "every frame shows the old picture or the new one")
	if stall != INF:
		_check(maxf(w["longest"], 0.0 if on_cpu else w["first"]) < stall * 0.5, "no frame waits for the compile (under half of the change at once)")
	await _settle()
	var img := get_viewport().get_texture().get_image()
	var a := img.get_pixel(int(img.get_width() * 0.27), img.get_height() / 2)
	var b := img.get_pixel(int(img.get_width() * 0.73), img.get_height() / 2)
	_check(_seen(1) == 2 and b.b < a.b * 0.9 and b.b > 0.05, "the second material changed too and kept its parameter (%.2f, %.2f)" % [a.b, b.b])

	if pt and on_cpu:
		_finish()
		return
	print("called off, and asked for something else")
	mat.shader = _shader(OLD, 1)
	await _settle()
	mat.set_shader_when_ready(_shader(NEW, long))
	await RenderingServer.frame_post_draw
	mat.shader = _shader(OTHER, 1)
	w = await _watch(0, 2, 8.0)
	_check(not 2 in w["seen"] and w["seen"].back() == 1, "set_shader() calls a pending one off")
	mat.set_shader_when_ready(_shader(NEW, long))
	await RenderingServer.frame_post_draw
	mat.set_shader_when_ready(_shader(OLD, 4))
	w = await _watch(0, 0)
	_check(not 2 in w["seen"] and w["seen"].back() == 0, "the last one asked for wins")
	await _settle()

	# Dropped with everything it needs while it compiles.
	mat.set_shader_when_ready(_shader(NEW, long))
	await RenderingServer.frame_post_draw
	body.material_override = null
	mat = null
	await _settle()
	_check(RenderingServer.get_rendering_not_ready_reasons() == 0, "a material freed while it waits leaves nothing behind")

	print("RenderingServer.shader_prepare_for_mesh(): a new body")
	var fresh := Shader.new()
	var fresh_code := _code(OTHER, long)
	var task := WorkerThreadPool.add_task(func() -> void:
		fresh.code = fresh_code
		fresh.get_rid())
	var told := [false]
	var longest := 0.0
	var frames := 0
	var asked := false
	var last := Time.get_ticks_usec()
	var start := Time.get_ticks_msec()
	while not told[0] and Time.get_ticks_msec() - start < 60000:
		if not asked and WorkerThreadPool.is_task_completed(task):
			asked = true
			WorkerThreadPool.wait_for_task_completion(task)
			RenderingServer.shader_prepare_for_mesh(fresh.get_rid(), body2.mesh.get_rid(), true, func() -> void: told[0] = true)
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		longest = maxf(longest, (now - last) / 1000.0)
		last = now
		frames += 1
	print("  longest frame %.0f ms, %d frames, %d ms until it may show" % [longest, frames, Time.get_ticks_msec() - start])
	_check(told[0], "its owner is told")
	if stall != INF:
		_check(longest < stall * 0.5, "no frame waits for the compile (under half of the change at once)")
	var before := _compiles()
	body2.material_override = ShaderMaterial.new()
	body2.material_override.shader = fresh
	await RenderingServer.frame_post_draw
	await RenderingServer.frame_post_draw
	_check(_seen(1) == 1, "it shows at once then")
	_check(_compiles() == before, "nothing it is drawn with was missing (%d compiled in its first frames)" % (_compiles() - before))

	_finish()


# Pipelines a draw had to wait for so far.
func _compiles() -> int:
	return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW)


func _finish() -> void:
	print("SHADERSWAP_RESULT %s" % ("FAIL" if failed else "PASS"))
	get_tree().quit(1 if failed else 0)
