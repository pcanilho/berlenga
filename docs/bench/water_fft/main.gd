extends SceneTree
# The sea's shared memory FFT (modules/water/water_fft_rows.glsl) against the exact answer, for every grid size from 8
# to 1024: a field of a few single waves goes in, and the transform must be the sum of those waves at every point.
# Needs a rendering device, no scene and no PhysX:
#   godot --path docs/bench/water_fft --rendering-driver vulkan --script main.gd
#   -- --shader=PATH   another version of the shader (its LOG2N line is replaced; without one, the sizes are uniforms)
# Prints a line per size and FAIL or OK, and exits with 1 on a FAIL. Allowed error: 5e-6 of the waves' summed height.

const ALLOWED := 5e-6
const WAVES := 5

func _init() -> void:
	var path := ProjectSettings.globalize_path("res://../../../modules/water/water_fft_rows.glsl")
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shader="):
			path = a.get_slice("=", 1)
	var text := FileAccess.get_file_as_string(path).replace("#[compute]\n", "")
	var rd := RenderingServer.create_local_rendering_device()
	if rd == null or text.is_empty():
		printerr("FAIL: no rendering device, or no shader at ", path)
		quit(1)
		return
	var ok := true
	for log2n in range(3, 11):
		ok = _check(rd, text, log2n) and ok
	print("OK" if ok else "FAIL")
	quit(0 if ok else 1)

func _check(rd: RenderingDevice, text: String, log2n: int) -> bool:
	var n := 1 << log2n
	var per_size := text.contains("#define LOG2N 8\n")
	var source := RDShaderSource.new()
	source.source_compute = text.replace("#define LOG2N 8\n", "#define LOG2N %d\n" % log2n)
	var spirv := rd.shader_compile_spirv_from_source(source)
	if spirv.compile_error_compute != "":
		printerr(spirv.compile_error_compute)
		return false
	var shader := rd.shader_create_from_spirv(spirv)
	var pipeline := rd.compute_pipeline_create(shader)

	# Each of the four fields: a few modes with their own height and phase.
	var rng := RandomNumberGenerator.new()
	rng.seed = log2n
	var modes: Array = []
	var ins: Array[RID] = []
	var mid: Array[RID] = []
	var out: Array[RID] = []
	var sizes := n * n * 8
	for f in 4:
		var data := PackedVector2Array()
		data.resize(n * n)
		var list: Array = []
		for w in WAVES:
			var kx := rng.randi_range(0, n - 1)
			var kz := rng.randi_range(0, n - 1)
			var c := Vector2(rng.randf_range(-1, 1), rng.randf_range(-1, 1))
			data[kz * n + kx] += c
			list.append([kx, kz, c])
		modes.append(list)
		ins.append(rd.storage_buffer_create(sizes, data.to_byte_array()))
		mid.append(rd.storage_buffer_create(sizes))
		out.append(rd.storage_buffer_create(sizes))

	var groups := maxi(1, n / maxi(1, 1024 / n)) if per_size else n
	var cl := rd.compute_list_begin()
	rd.compute_list_bind_compute_pipeline(cl, pipeline)
	for horiz: int in [1, 0]:
		var params := rd.uniform_buffer_create(16, PackedInt32Array([n, log2n, horiz, 0]).to_byte_array())
		var from := ins if horiz == 1 else mid
		var to := mid if horiz == 1 else out
		var uniforms: Array[RDUniform] = []
		for b in 9:
			var u := RDUniform.new()
			u.uniform_type = RenderingDevice.UNIFORM_TYPE_UNIFORM_BUFFER if b == 0 else RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
			u.binding = b
			u.add_id(params if b == 0 else (from[b - 1] if b <= 4 else to[b - 5]))
			uniforms.append(u)
		rd.compute_list_bind_uniform_set(cl, rd.uniform_set_create(uniforms, shader, 0), 0)
		rd.compute_list_dispatch(cl, 1, groups, 4)
		rd.compute_list_add_barrier(cl)
	rd.compute_list_end()
	rd.submit()
	rd.sync()

	var worst := 0.0
	for f in 4:
		var got := rd.buffer_get_data(out[f]).to_vector2_array()
		var height := 0.0
		for m: Array in modes[f]:
			height += (m[2] as Vector2).length()
		# Every point of the small grids, a spread of 4096 points of the large ones.
		var count := mini(n * n, 4096)
		for i in count:
			var at := i if count == n * n else rng.randi_range(0, n * n - 1)
			var want := Vector2.ZERO
			for m: Array in modes[f]:
				var turns: int = (int(m[0]) * (at % n) + int(m[1]) * (at / n)) % n
				want += (m[2] as Vector2).rotated(TAU * turns / n)
			worst = maxf(worst, got[at].distance_to(want) / height)
	print("N %4d  largest error %.2f millionths of the waves' height" % [n, worst * 1e6])
	return worst <= ALLOWED
