extends Node


func _ready() -> void:
	print("MVK_ENV method=%s heap=[%s] argument_buffers=[%s] marker=[%s]" % [RenderingServer.get_current_rendering_method(),
			OS.get_environment("MVK_CONFIG_USE_MTLHEAP"), OS.get_environment("MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS"), OS.get_environment("BERLENGA_MVK_MOBILE")])
	get_tree().quit()
