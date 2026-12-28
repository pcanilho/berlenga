extends SceneTree
# The scree's stones drawn up close (tm_rd_pom, tm_rock_detail and tm_rd_stone_color of
# modules/terrain_material/terrain_material_3d.cpp), on their own on a slope: what a pixel's march asks for, and whether
# another version of the same code draws the same stones. Needs a rendering device, no scene:
#   godot --path docs/bench/scree_march --rendering-driver vulkan --script main.gd
#   -- --source=PATH    the terrain material to run (the checkout's own if left out)
#   -- --against=PATH   a second one to compare with it, for example from: git show main:modules/terrain_material/terrain_material_3d.cpp
#   -- --hashed         works out every random value, as rendering/terrain/material/noise_from_table off does (Compatibility
#                       always); without it a version that has the table reads it, from the engine's own material
#   -- --out=DIR        writes a picture for each view and version
#   -- --size=WxH       pixels (640x360)
# Prints for each view the searches of the 27 cells, the hashes, the stones read and the march's steps, a pixel. With
# --against: the pixels whose hit moved by more than a pixel, and those whose colour differs by more than 8 of 255.
# FAIL (exit code 1) when over ALLOWED of the pixels differ.

const ALLOWED := 0.002
# The camera's distance along its middle ray, and the angle between that ray and the ground (degrees).
const VIEWS := [[2.0, 50.0], [2.0, 15.0], [8.0, 30.0], [8.0, 10.0], [40.0, 30.0]]

const HEAD := """#version 450
#extension GL_EXT_control_flow_attributes : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(std430, set = 0, binding = 0) buffer Out { vec4 px[]; };
layout(std430, set = 0, binding = 1) buffer Count { uint count[]; };
layout(push_constant) uniform Params { ivec2 size; float dist; float angle; };
layout(set = 0, binding = 2) uniform sampler2D tm_vn_table;
layout(set = 0, binding = 3) uniform sampler2D tm_rd_near_list;
const float tm_rock_detail_scale = 1.0;
"""
const MAIN := """
void main() {
	ivec2 at = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(at, size))) {
		return;
	}
	// A slope of 32 degrees (talus at rest) a kilometre from the origin, seen up the slope.
	const vec3 n = normalize(vec3(0.3, 0.848, 0.437));
	const vec3 along = normalize(cross(n, vec3(0.0, 1.0, 0.0)));
	const vec3 up_slope = cross(along, n);
	const vec3 middle = vec3(812.3, 140.7, -1093.1);
	vec3 fwd = up_slope * cos(angle) - n * sin(angle);
	vec3 eye = middle - fwd * dist;
	vec3 upv = cross(along, fwd);
	upv = dot(upv, n) < 0.0 ? -upv : upv;
	vec2 ndc = (vec2(at) + 0.5 - 0.5 * vec2(size)) / float(size.y) * 2.0;
	const float half_fov = tan(radians(35.0));
	vec3 v = normalize(fwd + (along * ndc.x - upv * ndc.y) * half_fov);
	float down = -dot(v, n);
	uint idx = uint(at.y * size.x + at.x) * 2u;
	px[idx] = px[idx + 1u] = vec4(0.0);
	if (down < 0.02) {
		return; // over the horizon
	}
	float t = dot(eye - middle, n) / down;
	vec3 wp = eye + v * t;
	float cone = t * 2.0 * half_fov / float(size.y);
	vec3 t1 = normalize(cross(v, n));
	vec3 t2 = cross(n, t1);
	vec3 dx = t1 * cone, dy = t2 * cone / max(down, 0.05);
	float fp = max(length(dx), length(dy));
	float h = TM_RD_STONE_H * (1.0 - smoothstep(0.03, 0.08, fp));
	vec3 l = normalize(n * 0.6 + along * 0.7 + up_slope * 0.2);
	TmRdNear big = tm_rd_near_none(), chip = tm_rd_near_none();
	vec3 p = wp;
	float depth = 0.0, sun = 1.0, shade;
	if (h > 0.002) {
		p = tm_rd_pom(wp, n, v, h, 0.5, tm_rd_clamp(fp, 0.18), fp, l, cone, big, chip, depth, sun);
	}
	DETAIL
	px[idx] = vec4(p - wp, fp);
	px[idx + 1u] = vec4(color * shade * (0.25 + 0.75 * sun * max(dot(sn, l), 0.0)) * 0.45, sun);
	atomicAdd(count[0], n_search);
	atomicAdd(count[1], n_hash);
	atomicAdd(count[2], n_stone);
	atomicAdd(count[3], n_step);
	atomicAdd(count[4], 1u);
}
"""

var tables: Array[RID] = [] # the table's texture and the cell lists', on the local device
var sampler: RID
var hashed := false

func _init() -> void:
	var args := {"source": ProjectSettings.globalize_path("res://../../../modules/terrain_material/terrain_material_3d.cpp"), "size": "640x360"}
	for a in OS.get_cmdline_user_args():
		args[a.get_slice("=", 0).trim_prefix("--")] = a.get_slice("=", 1)
	var size := Vector2i(int(args.size.get_slice("x", 0)), int(args.size.get_slice("x", 1)))
	var rd := RenderingServer.create_local_rendering_device()
	if rd == null:
		printerr("FAIL: no rendering device")
		quit(1)
		return
	hashed = args.has("hashed")
	_make_tables(rd)
	var ok := true
	var first: Array = _run(rd, args.source, size, args.get("out", ""), "a")
	ok = first.size() == VIEWS.size()
	if ok and args.has("against"):
		var second: Array = _run(rd, args.against, size, args.get("out", ""), "b")
		ok = second.size() == VIEWS.size()
		for i in (VIEWS.size() if ok else 0):
			ok = _compare(VIEWS[i], first[i], second[i]) and ok
	print("OK" if ok else "FAIL")
	quit(0 if ok else 1)

# The two textures of the engine that runs this, copied to the local device (one texel where it has none).
func _make_tables(rd: RenderingDevice) -> void:
	sampler = rd.sampler_create(RDSamplerState.new())
	var material := TerrainMaterial3D.new()
	for parameter: String in ["tm_vn_table", "tm_rd_near_list"]:
		var texture: Texture2D = material.get_shader_parameter(parameter)
		var image := texture.get_image() if texture else Image.create_empty(1, 1, false, Image.FORMAT_RGBA8)
		var format := RDTextureFormat.new()
		format.width = image.get_width()
		format.height = image.get_height()
		format.format = RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
		format.usage_bits = RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_CAN_UPDATE_BIT
		tables.append(rd.texture_create(format, RDTextureView.new(), [image.get_data()]))

# The code between two marks replaced by one of the module's string constants, as _noise_from_table_code() does.
func _from_table(code: String, text: String, name: String, constant: String) -> String:
	var from := code.find("// %s: computed" % name)
	var to := code.find("// %s: end" % name)
	var at := text.find("%s = R\"(" % constant)
	if from < 0 or to < 0 or at < 0:
		return code
	at = text.find("(", at) + 1
	var table := text.substr(at, text.find("\n)\";", at) - at)
	return code.substr(0, from) + RegEx.create_from_string("uniform sampler2D [^\\n]*").sub(table, "") + "\n" + code.substr(to)

# The stones' functions out of the module's source, with a counter in each of the four that cost.
func _shader(path: String) -> String:
	var text := FileAccess.get_file_as_string(path)
	var from := text.find("vec3 tm_rd_hash3(vec3 p) {")
	var to := text.find("\n)\";", text.find("vec3 tm_rd_pom("))
	if from < 0 or to < 0:
		printerr("No stones in ", path)
		return ""
	var source := text
	text = text.substr(from, to - from)
	var joints := RegEx.create_from_string("\\n\\)\"(;[\\s\\S]*?c \\+= |\\s*)R\"\\(") # where one string literal ends and the next begins
	text = joints.sub(text, "\n", true)
	if not hashed and source.contains("tm_vn_table_code = "):
		var noise := _from_table("// tm_vn: computed\n// tm_vn: end\n", source, "tm_vn", "tm_vn_table_code")
		text = _from_table(text, source, "tm_rd_near_cell", "tm_rd_near_cell_table_code")
		text = _from_table(text, source, "tm_rd_near", "tm_rd_near_list_code")
		var at := text.find("// tm_rd_noise: computed")
		text = noise + text.substr(0, at) + "float tm_rd_noise(vec3 p) {\n\treturn tm_vn(p);\n}\n" + text.substr(text.find("// tm_rd_noise: end"))
	for c: Array in [["vec3 tm_rd_hash3(vec3 p) {", "n_hash"], ["TmRdNear tm_rd_near(vec3 p) {", "n_search"], ["out float se) {\n\tfloat h2", "n_stone"], ["for (int m = 0; m < 160; m++) {", "n_step"]]:
		if text.count(c[0]) != 1:
			printerr("Not found once: ", c[0])
			return ""
		text = text.replace(c[0], c[0].replace("{", "{ %s++; " % c[1]))
	var main := MAIN
	var with_stone := text.contains("vec3 tm_rd_stone_color(vec3 p, float wmax, vec3 stone_at)") # the colour takes the normal's stone
	main = main.replace("DETAIL", "vec3 stone, sn = tm_rock_detail(p, n, n, 0.0, 1.0, 1.0, dx, dy, big, chip, shade, stone);\n\tvec3 color = tm_rd_stone_color(p, fp, stone);" if with_stone
			else "vec3 sn = tm_rock_detail(p, n, n, 0.0, 1.0, 1.0, dx, dy, big, chip, shade);\n\tvec3 color = tm_rd_stone_color(p, fp, big, chip);")
	return HEAD + "uint n_search = 0u, n_hash = 0u, n_stone = 0u, n_step = 0u;\n" + text + main

func _run(rd: RenderingDevice, path: String, size: Vector2i, out: String, version: String) -> Array:
	var source := RDShaderSource.new()
	source.source_compute = _shader(path)
	if source.source_compute.is_empty():
		return []
	var spirv := rd.shader_compile_spirv_from_source(source)
	if spirv.compile_error_compute != "":
		printerr(spirv.compile_error_compute)
		return []
	var shader := rd.shader_create_from_spirv(spirv)
	var pipeline := rd.compute_pipeline_create(shader)
	var results := []
	for view: Array in VIEWS:
		var zero := PackedByteArray()
		zero.resize(32)
		var pixels := rd.storage_buffer_create(size.x * size.y * 32)
		var count := rd.storage_buffer_create(32, zero)
		var uniforms: Array[RDUniform] = []
		for b in 2:
			var u := RDUniform.new()
			u.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
			u.binding = b
			u.add_id([pixels, count][b])
			uniforms.append(u)
		for b in 2:
			var u := RDUniform.new()
			u.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
			u.binding = b + 2
			u.add_id(sampler)
			u.add_id(tables[b])
			uniforms.append(u)
		var params := PackedInt32Array([size.x, size.y]).to_byte_array()
		params.append_array(PackedFloat32Array([view[0], deg_to_rad(view[1])]).to_byte_array())
		var cl := rd.compute_list_begin()
		rd.compute_list_bind_compute_pipeline(cl, pipeline)
		rd.compute_list_bind_uniform_set(cl, rd.uniform_set_create(uniforms, shader, 0), 0)
		rd.compute_list_set_push_constant(cl, params, params.size())
		rd.compute_list_dispatch(cl, ceili(size.x / 8.0), ceili(size.y / 8.0), 1)
		rd.compute_list_end()
		var start := Time.get_ticks_usec()
		rd.submit()
		rd.sync()
		var ms := (Time.get_ticks_usec() - start) / 1000.0
		var n := rd.buffer_get_data(count).to_int32_array()
		var px := maxf(n[4], 1.0)
		print("%s %4.0f m %2.0f deg  a pixel: searches %5.2f  hashes %6.1f  stones read %5.1f  steps %5.1f  (%.0f ms)" % [version, view[0], view[1], n[0] / px, n[1] / px, n[2] / px, n[3] / px, ms])
		var data := rd.buffer_get_data(pixels).to_float32_array()
		results.append(data)
		if out != "":
			var image := Image.create_empty(size.x, size.y, false, Image.FORMAT_RGB8)
			for i in size.x * size.y:
				image.set_pixel(i % size.x, i / size.x, Color(data[i * 8 + 4], data[i * 8 + 5], data[i * 8 + 6]).linear_to_srgb())
			image.save_png(out.path_join("%s_%dm_%d.png" % [version, view[0], view[1]]))
		rd.free_rid(pixels)
		rd.free_rid(count)
	return results

func _compare(view: Array, a: PackedFloat32Array, b: PackedFloat32Array) -> bool:
	var pixels := a.size() / 8
	var moved := 0
	var differ := 0
	for i in pixels:
		var o := i * 8
		if Vector3(a[o] - b[o], a[o + 1] - b[o + 1], a[o + 2] - b[o + 2]).length() > maxf(a[o + 3], 1e-4):
			moved += 1
		var ca := Color(a[o + 4], a[o + 5], a[o + 6]).linear_to_srgb()
		var cb := Color(b[o + 4], b[o + 5], b[o + 6]).linear_to_srgb()
		if maxf(absf(ca.r - cb.r), maxf(absf(ca.g - cb.g), absf(ca.b - cb.b))) > 8.0 / 255.0:
			differ += 1
	print("%4.0f m %2.0f deg  hit moved over a pixel: %d of %d, colour differs: %d" % [view[0], view[1], moved, pixels, differ])
	return differ <= ALLOWED * pixels
