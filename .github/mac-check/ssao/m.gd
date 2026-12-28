extends Node3D


func _ready() -> void:
	var check := preload("res://ssao_check.gd").new()
	add_child(check)
	if OS.has_environment("SSAO_CONTROL"):
		check.intensity = 0.0
	check.save_pictures = OS.get_environment("SSAO_OUT")
	await check.run()
	print("GRAPHICS ", RenderingServer.get_current_rendering_method(), " ", RenderingServer.get_current_rendering_driver_name(), " ", RenderingServer.get_video_adapter_name())
	print(check.to_text(), "SSAO_RESULT ", "PASS" if check.works() else "FAIL")
	get_tree().quit()
