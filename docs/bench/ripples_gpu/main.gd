extends Node
# The wind ripple automaton on the GPU (GroundRipplesGPU, ground/ripples/step_mode 2) against the CPU's
# (GroundRipples::step_field): one field grown on the CPU, then the same steps on both over patchy sand.
# Run with a RenderingDevice (not --headless), from this folder:
#   godot --path . -- [--n=320] [--grow=500] [--steps=60] [--seed=7] [--out=PREFIX]
# Prints a RESULT line (rms and max of the difference against the field's own rms, both wavelengths, times) and
# writes PREFIX_cpu.png, PREFIX_gpu.png and PREFIX_diff.png on one scale.

func _ready() -> void:
	var args := {}
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var n := int(args.get("n", "320"))
	var grow := int(args.get("grow", "500"))
	var steps := int(args.get("steps", "60"))
	var seed := int(args.get("seed", "7"))
	var out := String(args.get("out", "user://ripples"))
	if not GroundRipplesGPU.is_available():
		print("RESULT ripples_gpu error=no_rendering_device")
		get_tree().quit(1)
		return
	var g := GroundRipplesGPU.new()
	var r: Dictionary = g.compare_with_cpu(n, grow, steps, seed)
	if r.has("error"):
		print("RESULT ripples_gpu error=", r["error"])
		get_tree().quit(1)
		return
	r["cpu_image"].save_png(out + "_cpu.png")
	r["gpu_image"].save_png(out + "_gpu.png")
	r["diff_image"].save_png(out + "_diff.png")
	print("RESULT ripples_gpu n=%d steps=%d rms_diff_mm=%.5f max_diff_mm=%.5f rms_field_mm=%.5f wavelength_cpu_cm=%.2f wavelength_gpu_cm=%.2f cpu_ms=%.1f gpu_ms=%.1f" % [n, steps, float(r["rms_diff"]) * 1000.0, float(r["max_diff"]) * 1000.0, float(r["rms_cpu"]) * 1000.0, float(r["wavelength_cpu"]) * 100.0, float(r["wavelength_gpu"]) * 100.0, float(r["cpu_ms"]), float(r["gpu_ms"])])
	get_tree().quit(0)
