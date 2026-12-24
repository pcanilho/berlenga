# Low priority tasks borrow idle worker threads (docs/ideas/valley-main-thread-cpu.md, "Idle workers take background
# work"): how many run at once, that they make way for other tasks, that each runs exactly once.
# godot --headless --path docs/bench/worker_pool --script borrow_test.gd
extends SceneTree

const SHARE := 0.3
const IDLE := 0.75

var fails := 0
var lock := Mutex.new()
var running := 0
var most := 0
var ran := PackedInt32Array()


func check(ok: bool, what: String) -> void:
	print("%s: %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		fails += 1


func work(msec: int, slot: int = -1) -> void:
	lock.lock()
	running += 1
	most = maxi(most, running)
	if slot >= 0:
		ran[slot] += 1
	lock.unlock()
	OS.delay_msec(msec)
	lock.lock()
	running -= 1
	lock.unlock()


func item(i: int, msec: int, first_slot: int) -> void:
	work(msec, first_slot + i)


func finish(tasks: Array[int]) -> void:
	for t in tasks:
		WorkerThreadPool.wait_for_task_completion(t)


func _initialize() -> void:
	var n := OS.get_processor_count()
	var share := clampi(int(n * SHARE), 1, maxi(n - 1, 1))
	var limit := clampi(int(n * IDLE), share, maxi(n - 1, 1))
	ran.resize(4000)

	# Idle workers.
	var tasks: Array[int] = []
	var t := Time.get_ticks_msec()
	for i in limit * 6:
		tasks.append(WorkerThreadPool.add_task(work.bind(50, i), false))
	while not WorkerThreadPool.is_task_completed(tasks[-1]):
		OS.delay_msec(1)
	finish(tasks)
	var took := Time.get_ticks_msec() - t
	check(most == limit, "%d threads: %d low priority tasks at once (their own share %d, limit %d)" % [n, most, share, limit])
	check(took < 50 * 6 * 1.6, "%d tasks of 50 ms in %d ms" % [limit * 6, took])

	# A split-up job on every thread it may have: the other tasks get theirs within an item or two.
	most = 0
	ran.fill(0)
	var group := WorkerThreadPool.add_group_task(item.bind(4, 0), 400, -1, false)
	OS.delay_msec(60)
	var before := most
	var waits: Array[float] = []
	for k in 10:
		tasks.clear()
		var t0 := Time.get_ticks_usec()
		for i in n - share:
			tasks.append(WorkerThreadPool.add_task(work.bind(8, 1000 + k * n + i), true))
		finish(tasks)
		waits.append((Time.get_ticks_usec() - t0) / 1000.0)
		OS.delay_msec(5)
	WorkerThreadPool.wait_for_group_task_completion(group)
	waits.sort()
	check(before == limit, "a group of low priority took %d threads" % before)
	check(waits[5] < 8.0 + 2 * 4.0 + 4.0, "%d normal tasks of 8 ms beside it: median %.1f ms, longest %.1f" % [n - share, waits[5], waits[-1]])
	check(ran.slice(0, 400).count(1) == 400, "each of its 400 items ran once")

	# Everything at once.
	ran.fill(0)
	var groups: Array[int] = []
	tasks.clear()
	for k in 10:
		groups.append(WorkerThreadPool.add_group_task(item.bind(0, k * 200), 200, -1, k % 2 == 0))
		for i in 40:
			tasks.append(WorkerThreadPool.add_task(work.bind(0, 2000 + k * 40 + i), i % 3 == 0))
	for g in groups:
		WorkerThreadPool.wait_for_group_task_completion(g)
	finish(tasks)
	check(ran.slice(0, 2400).count(1) == 2400, "2,000 items and 400 tasks of both kinds ran once each")
	print("BORROW_RESULT %s" % ("PASS" if fails == 0 else "FAIL"))
	quit(0 if fails == 0 else 1)
