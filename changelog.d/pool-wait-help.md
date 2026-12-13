### Changed
- A group added with a Callable keeps running on pool threads when a thread waits for it; only native and template groups have the waiting thread run their items.

### Added
- `BERLENGA_SLOW_POOL_MS` also prints every group or task wait longer than the threshold, with how long its first share queued and what each pool thread was running when the wait began.
