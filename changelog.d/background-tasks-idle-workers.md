### Changed
- WorkerThreadPool: low priority tasks (plant tiles, cloud shadow maps, terrain maps) may use up to half of the threads
  while those have nothing else to do, instead of 30% at all times
  (threading/worker_pool/low_priority_idle_thread_ratio). Split-up ones hand the thread back when a frame's task waits.
