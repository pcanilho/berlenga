extends SceneTree
# Regression check (run with a Vulkan driver, not headless): godot --path . --rendering-driver vulkan -s occluder_threads.gd
# Before the occlusion culler's occluder RIDs were thread-safe this printed "Attempting to initialize the wrong RID".
# Occluder3D made on workers while the main thread makes and drops others (a streamed cell's load).
var keep := []
var m := Mutex.new()
func _work(i: int) -> void:
	var o := BoxOccluder3D.new()
	o.size = Vector3(1 + i % 7, 2, 3)
	m.lock()
	keep.append(o)
	m.unlock()
func _initialize() -> void:
	for round in 40:
		var gid := WorkerThreadPool.add_group_task(_work, 200)
		for k in 200:
			var a := BoxOccluder3D.new()
			a.size = Vector3(2, 2, 2)
			a = null
		WorkerThreadPool.wait_for_group_task_completion(gid)
		keep.clear()
	print("OCCTEST done")
	quit()
