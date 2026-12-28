extends "res://phone_scene.gd"
# What two switches of the Mobile renderer save or cost in a dense meadow, on the phone itself: each switched off, on, off
# and on again in one launch, over the same camera path. Compare a block only with its neighbours: phones change their
# clocks. All plants are the engine's own.
#   occlusion  rendering/gpu_driven/occlusion_culling_mobile, from between the plants: a bank hides a quarter of them
#   leaves     rendering/gpu_driven/part_culling: the bamboos' twigs tested one by one, or drawn with their culm: most are above the picture
#   thin       occlusion again from above the plants, where little is hidden
#              These with occlusion_culling_mobile_min_hidden at 0, so that it never rests: the times and *_hidden_ktris
#              say where the second pass starts to pay, which is what that setting's default should be.
#   movers     rendering/lights_and_shadows/directional_shadow/kept_cascades_draw_movers
# First it stands still and compares the pictures with each of the first two switches off and on: they must be the same.
# Twigs are tested only where the driver has buffer device addresses: elsewhere that switch must do nothing.
# --quick is for software drivers (fewer plants, nearer shadows, shorter waits, each switch once each way), --look saves one still and ends.

const OCCLUSION := "rendering/gpu_driven/occlusion_culling_mobile"
const OCCLUSION_MIN := "rendering/gpu_driven/occlusion_culling_mobile_min_hidden"
const LEAVES := "rendering/gpu_driven/part_culling"
const MOVERS := "rendering/lights_and_shadows/directional_shadow/kept_cascades_draw_movers"
const SIZE := 96.0
const SETTLE := 4.0
const LAP := 8.0 # Seconds of the camera's path: a block is whole laps.
const LAPS := 2
const QUICK_FRAMES := 6
const QUICK_SETTLE_FRAMES := 12
const STILL_FRAMES := 24 # Counts are read back some frames later, and the second one decides who takes part.
# Preset, metres between two plants of the kind.
const PLANTS := [
	[PlantGenerator.PRESET_BAMBOO, 4.0],
	[PlantGenerator.PRESET_BRACKEN, 1.4],
	[PlantGenerator.PRESET_MUGWORT, 1.2],
	[PlantGenerator.PRESET_KNAPWEED, 1.0],
	[PlantGenerator.PRESET_FALSE_OAT_GRASS, 0.6],
	[PlantGenerator.PRESET_COCKSFOOT, 0.6],
]

var _quick := false
var _leaves := RenderingServer.get_rendering_device().has_feature(RenderingDevice.SUPPORTS_BUFFER_DEVICE_ADDRESS)
var _rounds := 2 # How often a switch goes off and on.
var _eye := 0.9
var _walkers: Array[MeshInstance3D] = []


class Ground extends MeshInstance3D: # As TerrainDataMap3D reads it.
	var heights: Callable

	func get_height(p: Vector3) -> float:
		return heights.call(p.x, p.z)


# Rolling, with a bank across the view: what grows behind it is hidden from between the plants, not from above.
static func height(x: float, z: float) -> float:
	return 0.5 * sin(x * 0.11) + 0.4 * sin(z * 0.13 + 1.0) + 2.6 * exp(-(z + 15.0) * (z + 15.0) / 20.0)


func _ready() -> void:
	if not stage("meadow", 0.0, false):
		return
	sun.rotation_degrees = Vector3(-40, 150, 0)
	# Tall screens draw many pixels: about 720 lines, as a game on such a phone would.
	get_viewport().scaling_3d_scale = clampf(720.0 / minf(get_window().size.x, get_window().size.y), 0.25, 1.0)
	_quick = "--quick" in OS.get_cmdline_user_args() # A software driver: only that it runs.
	if _quick:
		get_viewport().scaling_3d_scale *= 0.25
		sun.directional_shadow_max_distance = 30.0
		_rounds = 1
	_ground()
	_plants()
	for i in 12:
		var walker := solid(Vector3(0.5, 1.8, 0.4), Color(0.6, 0.3, 0.2))
		add_child(walker)
		_walkers.append(walker)
	_move()
	if "--look" in OS.get_cmdline_user_args(): # The view, standing still.
		set_process(false)
		for i in 12:
			await get_tree().process_frame
		await shot("look")
		finish()
		return
	number("leaves_supported", _leaves)
	print("  twigs one by one: ", "yes" if _leaves else "not on this driver")
	await _block("warm_up", SETTLE)
	ProjectSettings.set_setting(OCCLUSION_MIN, 0.0)
	await _same_pictures()
	await _pairs("occlusion", OCCLUSION)
	check(report["occlusion_on%d_split_frames" % _rounds] > 0, "between the plants the second pass runs")
	check(report["occlusion_on%d_hidden_ktris" % _rounds] > 0, "and leaves plants out")
	check(report["occlusion_off%d_split_frames" % _rounds] == 0, "off, it doesn't run")
	await shot("between")

	if _leaves:
		await _pairs("leaves", LEAVES)
		check(report["leaves_on%d_parts_tested" % _rounds] > 0, "twigs are tested one by one")
		check(report["leaves_off%d_parts_tested" % _rounds] == 0, "off, they aren't")

	_eye = 6.0
	await _pairs("thin", OCCLUSION)
	await shot("above")
	ProjectSettings.set_setting(OCCLUSION_MIN, 1.0)

	_eye = 0.9
	await _pairs("movers", MOVERS)
	finish()


func _process(_delta: float) -> void:
	_move()


func _same_pictures() -> void:
	set_process(false)
	var stills: Array[Image] = []
	for step: Array in [["whole", false, false], ["plants", true, false], ["leaves", true, true]]:
		ProjectSettings.set_setting(OCCLUSION, step[1])
		ProjectSettings.set_setting(LEAVES, step[2])
		await _wait(0.0, STILL_FRAMES)
		stills.append(await shot(step[0]))
		var counters := RenderingServer.get_perf_feature_counters()
		check((counters.mobile_occlusion > 0) == step[1] and (counters.parts_tested > 0) == (step[2] and _leaves), "the still \"%s\" is drawn that way" % step[0])
	for i in [1, 2]:
		var share := changed(stills[0], stills[i])
		number("still_changed_" + ["", "plants", "leaves"][i], share)
		check(share < 0.0005, "hidden %s left out: the same picture (%.5f of it differs)" % [["", "plants", "leaves"][i], share])
	set_process(true)


func _pairs(p_name: String, p_setting: String) -> void:
	for i in _rounds:
		for on in [false, true]:
			ProjectSettings.set_setting(p_setting, on)
			await _block("%s_%s%d" % [p_name, "on" if on else "off", i + 1], LAP * LAPS)
	ProjectSettings.set_setting(p_setting, true)


# Real seconds, as --fixed-fps counts others, and enough frames for the counts to be read back.
func _wait(p_seconds: float, p_frames: int) -> void:
	var began := Time.get_ticks_usec()
	var frames := 0
	while frames < p_frames or (not _quick and Time.get_ticks_usec() - began < p_seconds * 1e6):
		await get_tree().process_frame
		frames += 1


func _block(p_key: String, p_seconds: float) -> void:
	await _wait(SETTLE, QUICK_SETTLE_FRAMES if _quick else STILL_FRAMES)
	var viewport := get_viewport().get_viewport_rid()
	var gpu := []
	var frame := []
	var hidden := []
	var split := 0
	var first := RenderingServer.get_perf_feature_counters()
	var began := Time.get_ticks_usec()
	var last := began
	while frame.size() < QUICK_FRAMES or (not _quick and Time.get_ticks_usec() - began < p_seconds * 1e6):
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		frame.append((now - last) / 1000.0)
		last = now
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
		var counters := RenderingServer.get_perf_feature_counters()
		split += 1 if counters.mobile_occlusion > 0 else 0
		hidden.append(counters.mobile_occlusion_hidden_ktris)
	var after := RenderingServer.get_perf_feature_counters()
	for key in ["shading_barriers", "shading_barriers_vertex"]:
		if first.has(key):
			number("%s_%s_a_frame" % [p_key, key], snappedf((after[key] - first[key]) / float(frame.size()), 0.1))
	for list: Array in [gpu, frame, hidden]:
		list.sort()
	number(p_key + "_gpu_ms", snappedf(gpu[gpu.size() / 2], 0.01))
	number(p_key + "_frame_ms", snappedf(frame[frame.size() / 2], 0.01))
	number(p_key + "_fps", snappedf(frame.size() * 1e6 / (last - began), 0.1))
	number(p_key + "_frames", frame.size())
	number(p_key + "_split_frames", split)
	number(p_key + "_hidden_ktris", hidden[hidden.size() / 2])
	number(p_key + "_parts_tested", after.parts_tested)
	number(p_key + "_parts_drawn", after.parts_drawn)
	number(p_key + "_ktris", RenderingServer.viewport_get_render_info(viewport, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME) / 1000)
	print("  %s: %s ms GPU, %s fps, split in %d of %d frames, %d thousand triangles hidden" % [p_key, report[p_key + "_gpu_ms"], report[p_key + "_fps"], split, frame.size(), report[p_key + "_hidden_ktris"]])


# A slow loop between the plants, the same in every block to the second.
func _move() -> void:
	var a := Time.get_ticks_msec() / 1000.0 / LAP * TAU
	var at := Vector3(3.0 * cos(a), 0.0, 3.0 * sin(a))
	at.y = height(at.x, at.z) + _eye
	var ahead := Vector3(0.25 * sin(a), -0.02 if _eye < 2.0 else -0.35, -1.0)
	cam.look_at_from_position(at, at + ahead)
	for i in _walkers.size():
		var x := fposmod(i * 5.0 + a * 2.0, 40.0) - 20.0
		var z := -4.0 - i * 3.0
		_walkers[i].position = Vector3(x, height(x, z) + 0.9, z)


func _ground() -> void:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	const N := 64
	for z in N + 1:
		for x in N + 1:
			var p := Vector2(x, z) / N * SIZE - Vector2.ONE * SIZE / 2.0
			st.add_vertex(Vector3(p.x, height(p.x, p.y), p.y))
	for z in N:
		for x in N:
			var i := z * (N + 1) + x
			for k: int in [i, i + 1, i + N + 1, i + 1, i + N + 2, i + N + 1]:
				st.add_index(k)
	st.generate_normals()
	var ground := Ground.new()
	ground.name = "Ground"
	ground.heights = height
	ground.mesh = st.commit()
	ground.material_override = paint(Color(0.24, 0.2, 0.13))
	add_child(ground)


func _plants() -> void:
	var map := TerrainDataMap3D.new()
	map.name = "Map"
	map.size = SIZE
	map.resolution = int(SIZE)
	map.bake_on_ready = false
	add_child(map)
	map.height_source = NodePath("../Ground")
	map.bake()
	var biome := Biome.new()
	var species: Array[PlantSpecies] = []
	for plant: Array in PLANTS:
		var gen := PlantGenerator.new()
		gen.preset = plant[0]
		gen.apply_preset_colors()
		var one := PlantSpecies.new()
		one.meshes = [gen.generate()]
		one.spacing = plant[1] * (2.0 if _quick else 1.0)
		one.footprint = 0.1
		species.append(one)
	biome.species = species
	var field := VegetationField3D.new()
	field.far_volume = false
	field.populate_on_ready = false
	field.biome = biome
	add_child(field)
	field.data_map = NodePath("../Map")
	field.populate()
	number("plants", field.get_plant_count())
	check(field.get_plant_count() > 5000, "the meadow stands")
