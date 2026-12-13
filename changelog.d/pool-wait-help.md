### Changed
- A thread waiting for a WorkerThreadPool group added from C++ runs the group's remaining elements itself (the calling thread of a parallel-for), so a frame-critical wait no longer queues behind other long tasks; `BERLENGA_POOL_WAIT_HELP=0` turns it off.

### Added
- `BERLENGA_SLOW_POOL_MS` also prints every group or task wait longer than the threshold, with how long its first share queued and what each pool thread was running when the wait began.
