### Changed

- Forward+: the per-instance vertex state's jobs are gathered on worker threads.
- Path tracer: the memory of acceleration structures is read again only when one moved or was rebuilt, not every frame.
