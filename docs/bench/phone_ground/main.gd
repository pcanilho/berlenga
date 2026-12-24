# The virtual textured ground on a phone: a Landscape3D with TerrainMaterial3D on the Mobile renderer, a crater dug into it
# for steep faces. Checks that the pages the view asks for come in (rendering/terrain/virtual_texture), that tiles go to
# the page shader, and that the ground read from its pages looks like the blend they were baked from; reports what it costs.
# tools/phone_test.sh with SCENE=phone_ground, or
# godot --path docs/bench/phone_ground --rendering-driver vulkan --fixed-fps 30 -- [options]
#   --out=PREFIX     PREFIX_pages.png, PREFIX_blend.png, PREFIX_moved.png and PREFIX_report.json (default user://ground)
#   --frames=N       at most N frames until the pages are in (default 600)
#   --walk=M         metres walked for the last still (default 12)
#   --min-psnr=DB    pages against the blend (default 30)
#   --hidden         only asks for pages, from two sheets across the view: the hidden one's page must not be asked for
#                    (PAGE_FEEDBACK_DEBUG=1 prints the requests; tools/precheck.sh reads them)
#   --cache=N        N x N pages held instead of the quality level's. SwiftShader (Android emulator) unpacks a whole atlas in
#                    software after each page copied into it: --cache=8 there. Its times and memory then say nothing.
# The log ends with "PHONE_SCENE ground PASS", FAIL or UNSUPPORTED and why.
extends Node3D

const TIMED := 30 # frames a shot is timed over

var _args := {}
var _land: Landscape3D
var _cam: Camera3D
var _rows: Array[Dictionary] = []
var _faults: PackedStringArray = []


func _arg(name: String, fallback: String) -> String:
	return _args.get(name, fallback)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	if _args.has("cache"):
		for setting: String in ["rendering/terrain/virtual_texture/cache_pages", "rendering/terrain/virtual_texture/cache_pages.mobile"]:
			ProjectSettings.set_setting(setting, int(_args["cache"]))
	_run()


func _build() -> void:
	var gen := TerrainGenerator3D.new()
	gen.generate_on_ready = false
	for step: String in ["glacial_enabled", "glacial_converged", "tile_erosion_enabled", "strata_enabled", "dunes_enabled"]:
		gen.set(step, false)
	for age: String in ["deposition", "moraine_age", "scree_age", "meander_age", "outwash_age"]:
		gen.set(age, 0.0)
	gen.size = Vector2(512, 512)
	gen.cell_size = 16.0
	gen.seed = 3
	gen.uplift = 0.3
	add_child(gen)
	gen.generate()

	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.6
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 150.0
	add_child(sun)
	sun.look_at_from_position(Vector3(-300, 300, -120), Vector3.ZERO)

	_land = Landscape3D.new()
	_land.spacing = 1.0
	var ground := TerrainMaterial3D.new()
	ground.use_generator(gen)
	_land.material = ground
	add_child(_land)
	_land.source = _land.get_path_to(gen)
	_land.rebuild()
	_land.load_all_heights()

	var at := Vector3.ZERO
	at.y = _land.get_height(at)
	_cam = Camera3D.new()
	_cam.fov = 60.0
	_cam.near = 0.05
	add_child(_cam)
	var eye := at + Vector3(0, 0, 16)
	eye.y = maxf(_land.get_height(eye), at.y) + 4.0
	_cam.look_at_from_position(eye, at)
	_cam.make_current()
	_land.camera = _land.get_path_to(_cam)
	_land.add_crater(at, 5.0)
	_land.flush_edits()


func _frame() -> void:
	_land.update_lods_from_camera()
	await RenderingServer.frame_post_draw


# Until every page asked for is held, for long enough that tiles changed shader.
func _settle() -> int:
	var still := 0
	var limit := int(_arg("frames", "600"))
	for n in limit:
		await _frame()
		var vt := _land.get_virtual_texture()
		var held := vt != null and vt.is_ready() and vt.get_feedback_held_share() > 0.995 and vt.get_baked_last_frame() == 0
		still = still + 1 if held else 0
		if still >= 60:
			return n
	return limit


func _shot(name: String) -> Image:
	var rid := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(rid, true)
	var gpu := 0.0
	var cpu := 0.0
	for i in TIMED:
		await _frame()
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(rid) / TIMED
		cpu += (RenderingServer.viewport_get_measured_render_time_cpu(rid) + RenderingServer.get_frame_setup_time_cpu()) / TIMED
	RenderingServer.viewport_set_measure_render_time(rid, false)
	var vt := _land.get_virtual_texture()
	var stats := _land.get_stats()
	var row := {
		shot = name,
		gpu_ms = snappedf(gpu, 0.01),
		cpu_ms = snappedf(cpu, 0.01),
		draws = RenderingServer.viewport_get_render_info(rid, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
		triangles = RenderingServer.viewport_get_render_info(rid, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME),
		texture_mb = snappedf(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / 1048576.0, 0.1),
		pages_asked = vt.get_feedback_count(),
		pages_held_share = snappedf(vt.get_feedback_held_share(), 0.001),
		pages_resident = vt.get_resident_count(),
		pages_slots = vt.get_capacity(),
		page_format = vt.get_page_format(),
		page_shader_tiles = stats["page_shader_draws"],
		tiles = stats["instances"],
	}
	_rows.append(row)
	print("PHONE_GROUND ", JSON.stringify(row))
	var image := get_viewport().get_texture().get_image()
	image.save_png("%s_%s.png" % [_arg("out", "user://ground"), name])
	return image


func _psnr(p_a: Image, p_b: Image) -> float:
	return p_a.compute_image_metrics(p_b, false)["peak_snr"]


func _finish(p_result: String) -> void:
	var file := FileAccess.open(_arg("out", "user://ground") + "_report.json", FileAccess.WRITE)
	file.store_string(JSON.stringify({
		device = OS.get_model_name(),
		gpu = RenderingServer.get_video_adapter_name(),
		driver = RenderingServer.get_video_adapter_api_version(),
		size = [get_viewport().size.x, get_viewport().size.y],
		shots = _rows,
	}, "\t"))
	file.close()
	print("PHONE_SCENE ground ", p_result)
	get_tree().quit()


# Two sheets across the view, the far one hidden, each asking for a page of its own that no ground has (keys 7 and 5).
# PAGE_FEEDBACK_DEBUG=1 prints what a readback holds: the near one's 5 alone. They may discard, so nothing forces their
# depth test early.
func _hidden_sheets() -> void:
	for sheet: Vector2 in [Vector2(3.0, 7), Vector2(1.5, 5)]:
		var material := ShaderMaterial.new()
		material.shader = Shader.new()
		material.shader.code = "shader_type spatial;\nrender_mode unshaded;\nvoid fragment() {\n\tif (UV.x > 2.0) {\n\t\tdiscard;\n\t}\n\tALBEDO = vec3(0.5);\n\tPAGE_FEEDBACK = uvec2(0x8000000u, %du);\n}" % int(sheet.y)
		var quad := QuadMesh.new()
		quad.size = Vector2(30, 30)
		var instance := MeshInstance3D.new()
		instance.mesh = quad
		instance.material_override = material
		instance.position = Vector3(0, 0, -sheet.x)
		_cam.add_child(instance)
	for i in 48:
		await _frame()
	_finish("PASS" if _faults.is_empty() else "FAIL: " + "; ".join(_faults))


func _run() -> void:
	if RenderingServer.get_rendering_device() == null:
		_finish("UNSUPPORTED: no RenderingDevice (Compatibility)")
		return
	_build()
	var took := await _settle()
	print("PHONE_GROUND settled after %d frames" % took)
	var vt := _land.get_virtual_texture()
	if vt == null or not vt.is_ready():
		_finish("FAIL: the ground reads no pages after %d frames (%d of %d slots hold one)" % [took, vt.get_resident_count() if vt else 0, vt.get_capacity() if vt else 0])
		return
	if vt.get_feedback_held_share() < 0.0:
		# No buffer writes in fragment shaders, or too few storage buffers: pages by distance, never the page shader.
		print("PHONE_GROUND this device's draws ask for no pages")
	else:
		if vt.get_feedback_held_share() < 0.99:
			_faults.append("%.1f%% of the pages asked for are held" % (vt.get_feedback_held_share() * 100.0))
		if _land.get_stats()["page_shader_draws"] == 0:
			_faults.append("no tile is on the page shader")
	# Four times the memory. A run meant to test the phone formats must not pass on them.
	if vt.get_page_format() == "RGBA8" and ProjectSettings.get_setting("rendering/terrain/virtual_texture/compression"):
		_faults.append("the pages are uncompressed: the device samples neither BC nor ASTC and EAC")
	if _args.has("hidden"):
		await _hidden_sheets()
		return
	var pages := await _shot("pages")
	# The same view with the blend per pixel, which the pages were baked from.
	var reads := "rendering/terrain/virtual_texture/reads"
	ProjectSettings.set_setting(reads, false)
	for i in 8:
		await _frame()
	var blend := await _shot("blend")
	ProjectSettings.set_setting(reads, true)
	var psnr := _psnr(pages, blend)
	print("PHONE_GROUND pages against the blend: %.1f dB" % psnr)
	if psnr < float(_arg("min-psnr", "30")):
		_faults.append("the pages are %.1f dB from the blend" % psnr)
	var ahead := -_cam.global_basis.z
	ahead.y = 0.0
	for i in 60:
		var p := _cam.global_position + ahead.normalized() * float(_arg("walk", "12")) / 60.0
		p.y = maxf(p.y, _land.get_height(p) + 1.7)
		_cam.global_position = p
		await _frame()
	await _settle()
	await _shot("moved")
	_finish("PASS" if _faults.is_empty() else "FAIL: " + "; ".join(_faults))
