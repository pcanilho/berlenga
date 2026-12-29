extends Node
# docs/bench/mobile_upscaling's modes one after another in one app (times.gd).


func _ready() -> void:
	var check: Node = load("res://times.gd").new()
	check.modes = PackedStringArray(["off", "fsr1", "gsr1", "gsr2"])
	check.save_to = "user://"
	check.heavy = false
	add_child(check)
	await check.run()
	for line: String in check.to_text().split("\n"):
		print("UPSCALING_TIMES ", line)
	var file := FileAccess.open("user://upscaling_report.json", FileAccess.WRITE)
	file.store_string(JSON.stringify({"measured": check.measured, "pictures": check.pictures}, "\t"))
	file.close()
	var ran: bool = check.measured["gsr2"].upscaled > 0
	check.queue_free()
	print("PHONE_SCENE upscaling ", "PASS" if ran else "FAIL gsr2 upscaled nothing")
	get_tree().quit()
