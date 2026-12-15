### Fixed
- WorkerThreadPool: quitting could hang forever in `exit_languages_threads()` when a pool thread woke for the exit while a task was still queued; it now gets woken again once the queues are empty.
