extends Node3D
# PhysXFlow3D idle bench: one dust burst (a rockfall's, as PhysXRockDust3D makes it: 25 cm cells, heavier than the
# air, a 1 s burst), then nothing. Prints the grid's active blocks, its step time and the frame time each second:
# once the plume has faded and its blocks are freed, the grid should cost nothing (no step, no draw).
#   --secs=S   seconds simulated (default 60)
#   --clear    drop the gas (PhysXFlow3D.clear_gas, as PhysXRockDust3D does once the view is far from its plume) at
#              3 s, mid-plume: PASS when the blocks are gone and the grid idle within 2 frames
# Run with --fixed-fps 30. Render: VK_ICD_FILENAMES=.../lvp_icd.json xvfb-run -a godot --path . --rendering-driver
# vulkan --resolution 320x180 --fixed-fps 30 -- [--secs=S]
# PASS when the blocks are all freed by the end and the grid stops stepping after.

var secs := 60.0
var flow: PhysXFlow3D
var emitter: PhysXFlowEmitter3D


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--secs="): secs = float(a.substr(7))
	var cam := Camera3D.new()
	add_child(cam)
	cam.position = Vector3(0, 3, 12)
	cam.look_at(Vector3(0, 1, 0))
	flow = PhysXFlow3D.new()
	flow.cell_size = 0.25
	flow.max_blocks = 1024
	flow.combustion = false
	flow.buoyancy = 0.0
	flow.smoke_buoyancy = -0.3
	flow.smoke_fade = 0.08
	flow.vorticity = 5.0
	flow.emission_strength = 0.0
	flow.smoke_density = 1.5
	add_child(flow)
	emitter = PhysXFlowEmitter3D.new()
	emitter.radius = 0.6
	emitter.smoke = 20.0
	emitter.temperature = 0.0
	emitter.divergence = 18.0
	emitter.couple_rate = 4.0
	emitter.velocity = Vector3(0, 2, 0)
	flow.add_child(emitter)
	emitter.flow = emitter.get_path_to(flow)
	emitter.position = Vector3(0, 1, 0)
	var clear := "--clear" in OS.get_cmdline_user_args()
	var cleared_at := -1
	var frames := int(secs * 30)
	var last_frame := 0
	var freed_at := -1.0
	var steps_after := 0
	var t_sec := Time.get_ticks_usec()
	for f in frames:
		if f == 30:
			emitter.enabled = false
		if clear and f == 90:
			var t0 := Time.get_ticks_usec()
			flow.clear_gas()
			print("clear_gas: %.0f ms (blocks before %d)" % [(Time.get_ticks_usec() - t0) / 1000.0, int(flow.get_stats().get("active_blocks", -1))])
			cleared_at = f
		await get_tree().process_frame
		if clear and cleared_at >= 0 and f == cleared_at + 2:
			var cs: Dictionary = flow.get_stats()
			var ok_c := int(cs.get("active_blocks", -1)) == 0 and bool(cs.get("idle", false))
			print("%s clear_gas: %d blocks, idle %s two frames after" % ["PASS" if ok_c else "FAIL", int(cs.get("active_blocks", -1)), str(cs.get("idle", "?"))])
			get_tree().quit(0 if ok_c else 1)
			return
		var st: Dictionary = flow.get_stats()
		if freed_at < 0.0 and f > 30 and int(st.get("active_blocks", 1)) == 0:
			freed_at = f / 30.0
		if freed_at >= 0.0 and f / 30.0 > freed_at + 1.0 and not bool(st.get("idle", false)):
			steps_after += 1
		if f % 30 == 29:
			var now := Time.get_ticks_usec()
			print("t %2d s: %4d blocks, step %.1f ms, idle %s, %.0f ms a frame" % [(f + 1) / 30, int(st.get("active_blocks", -1)), float(st.get("step_ms", 0.0)), str(st.get("idle", "?")), (now - t_sec) / 1000.0 / (f + 1 - last_frame)])
			last_frame = f + 1
			t_sec = now
	var ok := freed_at >= 0.0 and steps_after == 0
	print("%s plume freed its blocks at %.0f s, %d frames stepped after" % ["PASS" if ok else "FAIL", freed_at, steps_after])
	get_tree().quit(0 if ok else 1)
