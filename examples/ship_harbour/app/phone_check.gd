class_name PhoneCheck
extends RefCounted
## Whether this phone can run the harbour. The bar is an iPhone 15 Pro (A17 Pro, 8 GB) or an Android phone with Vulkan
## and 6 GB. Anything else is told so, and may try.

enum Verdict { GOOD, WEAK, CANNOT_RUN }

## iPhone16,1 is the iPhone 15 Pro: the first with 8 GB and the A17 Pro.
const FIRST_IPHONE := 16
const ANDROID_MEMORY_GB := 5.0 # A 6 GB phone reports a little less than 6.

var verdict := Verdict.GOOD
var reason := ""


func _init() -> void:
	if RenderingServer.get_rendering_device() == null:
		verdict = Verdict.CANNOT_RUN
		reason = "The sea, the smoke and the cloth need Metal on an iPhone or Vulkan on an Android phone, and this one didn't start either."
	elif OS.get_name() == "iOS":
		var model := OS.get_model_name()
		if model.begins_with("iPhone") and model.trim_prefix("iPhone").to_int() < FIRST_IPHONE:
			_weak("It is made for an iPhone 15 Pro or newer.")
	elif OS.get_name() == "Android":
		var memory: int = OS.get_memory_info().physical
		if memory > 0 and memory / 1073741824.0 < ANDROID_MEMORY_GB:
			_weak("It is made for phones with 6 GB of memory or more.")


func _weak(needs: String) -> void:
	verdict = Verdict.WEAK
	reason = needs + " Here it may run slowly, or close itself when memory runs out."
