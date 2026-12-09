### Fixed
- Water breakers: the plunging lips are built on the physics thread instead of a worker group it waited on, which stalled the tick 95-160 ms every few seconds behind other worker jobs.
