### Changed
- WorkerThreadPool: a thread waiting for a group task runs the group's items no worker has taken yet, so a main-thread wait no longer sits behind unrelated long tasks (`BERLENGA_WTP_WAIT_HELPS=0` restores the old wait).
